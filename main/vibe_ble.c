// main/vibe_ble.c —— Vibe Key BLE 传输层（NimBLE，设备作 peripheral）。
#include "vibe_ble.h"
#include "vibe_ble_advertising.h"

#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/ble_hs_mbuf.h"
#include "host/util/util.h"
#include "host/ble_uuid.h"
#include "nimble/nimble_port.h"
#include "os/os_mbuf.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"


#include "demo_radio.h"

static const char *TAG = "vibe_ble";

// ESP-IDF 的 NimBLE port 以弱符号提供，官方示例同样自行声明。
void ble_store_config_init(void);

#define VIBE_BLE_STACK 6144 // NimBLE connection/discovery call depth; keep RX payloads off this stack.
#define VIBE_BLE_PRIO (configMAX_PRIORITIES - 4)
// 要装下 178 字节的语音帧并给未来留余地；能否协商到由中心设备决定。
#define VIBE_BLE_PREFERRED_MTU 512

// Vibe Key 服务：0000564B-8E7A-4F31-B3A9-5F7C2D1E6B40
//   TX（设备→Mac，Notify）      0000564C-…   RX（Mac→设备，Write）  0000564D-…
// BLE_UUID128_INIT 按 UUID 字节的逆序填写。
static const ble_uuid128_t s_svc_uuid =
    BLE_UUID128_INIT(VIBE_BLE_SERVICE_UUID_BYTES);
static const ble_uuid128_t s_tx_uuid =
    BLE_UUID128_INIT(0x40, 0x6b, 0x1e, 0x2d, 0x7c, 0x5f, 0xa9, 0xb3,
                     0x31, 0x4f, 0x7a, 0x8e, 0x4c, 0x56, 0x00, 0x00);
static const ble_uuid128_t s_rx_uuid =
    BLE_UUID128_INIT(0x40, 0x6b, 0x1e, 0x2d, 0x7c, 0x5f, 0xa9, 0xb3,
                     0x31, 0x4f, 0x7a, 0x8e, 0x4d, 0x56, 0x00, 0x00);

static uint16_t s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_tx_handle, s_rx_handle;
static bool s_subscribed;
static bool s_started;
static uint8_t s_addr_type;
static char s_name[24] = "VibeKey";
static SemaphoreHandle_t s_rx_mux;
static portMUX_TYPE s_status_mux = portMUX_INITIALIZER_UNLOCKED;
static vibe_ble_state_t s_public_state = VIBE_BLE_STARTING;
static int s_public_error;
static void set_status(vibe_ble_state_t state, int error) {
    portENTER_CRITICAL(&s_status_mux);s_public_state=state;s_public_error=error;portEXIT_CRITICAL(&s_status_mux);
}
void vibe_ble_status(vibe_ble_state_t *state, char *name, size_t capacity, int *error) {
    portENTER_CRITICAL(&s_status_mux);
    if(state)*state=s_public_state;
    if(error)*error=s_public_error;
    if(name&&capacity)snprintf(name,capacity,"%s",s_name);
    portEXIT_CRITICAL(&s_status_mux);
}
static vibe_wire_decoder_t s_decoder;
static void (*s_sink)(const vibe_wire_packet_t *, void *);
static void *s_sink_arg;
static volatile uint32_t s_tx_frames, s_rx_frames, s_dropped;

static int chr_access(uint16_t conn_handle, uint16_t attr_handle,
                      struct ble_gatt_access_ctxt *ctxt, void *arg) {
    (void)conn_handle; (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR || attr_handle != s_rx_handle) return 0;
    static uint8_t buf[VIBE_WIRE_MAX_FRAME];
    static vibe_wire_packet_t packet;
    if (!s_rx_mux || xSemaphoreTake(s_rx_mux, 0) != pdTRUE) return BLE_ATT_ERR_INSUFFICIENT_RES;
    uint16_t len = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, buf, sizeof(buf), &len) != 0 || len == 0) { xSemaphoreGive(s_rx_mux);return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN; }
    vibe_wire_decoder_feed(&s_decoder, buf, len);
    while (vibe_wire_decoder_next(&s_decoder, &packet) == 1) {
        s_rx_frames++;
        if (s_sink) s_sink(&packet, s_sink_arg);
    }
    xSemaphoreGive(s_rx_mux);
    return 0;
}

static const struct ble_gatt_svc_def s_gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &s_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]){
            {
                .uuid = &s_tx_uuid.u,
                .access_cb = chr_access,
                .flags = BLE_GATT_CHR_F_NOTIFY,
                .val_handle = &s_tx_handle,
            },
            {
                .uuid = &s_rx_uuid.u,
                .access_cb = chr_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
                .val_handle = &s_rx_handle,
            },
            { 0 },
        },
    },
    { 0 },
};

static int gap_event(struct ble_gap_event *event, void *arg);

static void advertise(void) {
    uint8_t advertisement[VIBE_BLE_LEGACY_AD_MAX], response[VIBE_BLE_LEGACY_AD_MAX];
    size_t adv_length=vibe_ble_advertisement(advertisement);
    size_t rsp_length=vibe_ble_scan_response(s_name,response);
    int rc=rsp_length?ble_gap_adv_set_data(advertisement,(int)adv_length):BLE_HS_EINVAL;
    if(rc==0)rc=ble_gap_adv_rsp_set_data(response,(int)rsp_length);
    struct ble_gap_adv_params params = { 0 };
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    if(rc==0)rc=ble_gap_adv_start(s_addr_type,NULL,BLE_HS_FOREVER,&params,gap_event,NULL);
    set_status(rc==0?VIBE_BLE_DISCOVERABLE:VIBE_BLE_UNAVAILABLE,rc);
    if(rc)ESP_LOGE(TAG,"BLE advertising failed: %d",rc);
}

static int gap_event(struct ble_gap_event *event, void *arg) {
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            s_conn_handle = event->connect.conn_handle;
            set_status(VIBE_BLE_LINKING,0);
            struct ble_gap_upd_params update={.itvl_min=12,.itvl_max=24,.latency=0,.supervision_timeout=400};
            int rc=ble_gap_update_params(s_conn_handle,&update);
            if(rc)ESP_LOGW(TAG,"BLE connection parameter request: %d",rc);
        } else {
            s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
            advertise();
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
        s_subscribed = false;
        vibe_wire_decoder_reset(&s_decoder);
        advertise();
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if(event->subscribe.attr_handle != s_tx_handle)break;
        s_subscribed = event->subscribe.cur_notify != 0;
        set_status(s_subscribed?VIBE_BLE_READY:VIBE_BLE_LINKING,0);
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        advertise();
        break;
    default:
        break;
    }
    return 0;
}

static void on_reset(int reason) {
    ESP_LOGW(TAG, "host reset: %d", reason);
    set_status(VIBE_BLE_UNAVAILABLE,reason);
    s_conn_handle = BLE_HS_CONN_HANDLE_NONE;
    s_subscribed = false;
}

static void on_sync(void) {
    uint8_t addr[6];
    int rc = ble_hs_util_ensure_addr(0);
    if (rc == 0) rc = ble_hs_id_infer_auto(0, &s_addr_type);
    if(rc==0)rc=ble_hs_id_copy_addr(s_addr_type,addr,NULL);
    if(rc!=0) { set_status(VIBE_BLE_UNAVAILABLE,rc);ESP_LOGE(TAG,"BLE address failed: %d",rc);return; }
    char name[sizeof(s_name)];snprintf(name,sizeof(name),"VibeKey-%02X%02X",addr[1],addr[0]);
    portENTER_CRITICAL(&s_status_mux);snprintf(s_name,sizeof(s_name),"%s",name);portEXIT_CRITICAL(&s_status_mux);
    ble_svc_gap_device_name_set(s_name);
    advertise();
}

static void ble_host_task(void *arg) {
    (void)arg;
    nimble_port_run();
    vTaskDelete(NULL);
}

void vibe_ble_start(void) {
    if (s_started) return;
    if (demo_radio_nvs_prepare() != ESP_OK) {
        set_status(VIBE_BLE_UNAVAILABLE,ESP_FAIL);
        ESP_LOGE(TAG, "NVS 不可用，BLE 未启动");
        return;
    }
    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        set_status(VIBE_BLE_UNAVAILABLE,err);
        ESP_LOGE(TAG, "nimble_port_init 失败: %d", err);
        return;
    }
    ble_store_config_init();
    ble_svc_gap_init();
    ble_svc_gatt_init();
    if (ble_gatts_count_cfg(s_gatt_svcs) != 0 || ble_gatts_add_svcs(s_gatt_svcs) != 0) {
        set_status(VIBE_BLE_UNAVAILABLE,ESP_FAIL);
        ESP_LOGE(TAG, "GATT 服务注册失败");
        return;
    }
    ble_att_set_preferred_mtu(VIBE_BLE_PREFERRED_MTU);
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.sync_cb = on_sync;
    vibe_wire_decoder_reset(&s_decoder);
    s_rx_mux = xSemaphoreCreateMutex();
    if(!s_rx_mux) { set_status(VIBE_BLE_UNAVAILABLE,ESP_ERR_NO_MEM);return; }
    s_started = true;
    if (xTaskCreate(ble_host_task, "vibe_ble", VIBE_BLE_STACK, NULL, VIBE_BLE_PRIO, NULL) != pdPASS) {
        ESP_LOGE(TAG, "BLE host 任务创建失败");
        s_started = false;
        set_status(VIBE_BLE_UNAVAILABLE,ESP_ERR_NO_MEM);
    }
}

bool vibe_ble_connected(void) {
    return s_conn_handle != BLE_HS_CONN_HANDLE_NONE && s_subscribed;
}

uint16_t vibe_ble_mtu(void) {
    if (s_conn_handle == BLE_HS_CONN_HANDLE_NONE) return 0;
    return ble_att_mtu(s_conn_handle);
}

int vibe_ble_send(const uint8_t *frame, size_t len) {
    if (!vibe_ble_connected()) return -1;
    uint16_t mtu = ble_att_mtu(s_conn_handle);
    if (mtu < 23) mtu = 23;
    // 一帧必须装进一个 notification：ATT 层不会替我们分片。
    if (len > (size_t)(mtu - 3)) {
        s_dropped++;
        return -1;
    }
    // Called from application workers, never from the NimBLE host callback.
    // A failed notify consumes its mbuf; each retry must allocate a new one.
    TickType_t started=xTaskGetTickCount();
    for(;;) {
        if(!vibe_ble_connected()) { s_dropped++;return -1; }
        struct os_mbuf *om=ble_hs_mbuf_from_flat(frame,(uint16_t)len);
        int rc=om?ble_gatts_notify_custom(s_conn_handle,s_tx_handle,om):BLE_HS_ENOMEM;
        if(rc==0) { s_tx_frames++;return 0; }
        bool temporary=rc==BLE_HS_ENOMEM || rc==BLE_HS_EAGAIN || rc==BLE_HS_EBUSY;
        if(!temporary || xTaskGetTickCount()-started>=pdMS_TO_TICKS(80)) { s_dropped++;return -1; }
        vTaskDelay(pdMS_TO_TICKS(2)>0?pdMS_TO_TICKS(2):1);
    }
}

void vibe_ble_set_sink(void (*sink)(const vibe_wire_packet_t *packet, void *arg), void *arg) {
    s_sink = sink;
    s_sink_arg = arg;
}

void vibe_ble_counters(uint32_t *tx, uint32_t *rx, uint32_t *dropped) {
    if (tx) *tx = s_tx_frames;
    if (rx) *rx = s_rx_frames;
    if (dropped) *dropped = s_dropped;
}

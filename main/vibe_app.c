// main/vibe_app.c —— Vibe Key 应用任务与 UI。
//
// 职责划分：
//   vibe_task   输入队列 + 语音会话状态机（录音键按住说话）+ 页面切换
//   vibe_usb_task  USB-Serial-JTAG 收发：HELLO 保活、下行 STATE/STATS/ERROR 分发
//   LVGL 任务   渲染；其他任务改 UI 一律先 bsp_lvgl_lock()
//
// 语音时序（对应 ../../Vibe-Key/protocol/vibe-key-protocol.md）：
//   录音键按下 → BUTTON(2,1) → 每 20ms 一包 AUDIO(session, seq++) →
//   松开 → BUTTON(2,0) → VOICE_END(session, seq)。采集失败发 VOICE_ABORT。
//   会话号非 0；序号从 0 连续递增，Mac 端严格校验。
#include "vibe_app.h"

#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "driver/usb_serial_jtag.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "vibe_wire.h"
#include "vibe_adpcm.h"
#include "vibe_ble.h"
#include "vibe_ui.h"
#include "vibe_interaction.h"

#define VIBE_SAMPLE_HZ 16000
#define VIBE_SAMPLE_BITS 16
#define VIBE_CHANNELS 1
// 20ms 一包：16000Hz × 2 字节 × 0.02s = 640 字节，等于协议上限。
#define VIBE_AUDIO_CHUNK 640

#define VIBE_BLE_DOWNLINK_CAPACITY 8 // HELLO ACK + STATE + CONFIG + STATS + tick STATE/CONFIG/STATS + READY
#define VIBE_USB_RX_BUF 1024
#define VIBE_USB_TX_BUF 4096
#define VIBE_TX_TIMEOUT_MS 100

#define VIBE_TASK_STACK 8192
#define VIBE_USB_STACK 4096

// AgentState 原始值（与 Mac 端 VibeKeyCore/Model.swift 一致）。
#define VIBE_AGENT_UNKNOWN 0
#define VIBE_AGENT_IDLE 1
#define VIBE_AGENT_WORKING 2
#define VIBE_AGENT_WAITING 3
#define VIBE_AGENT_COMPLETED 4
#define VIBE_AGENT_FAILED 5
#define VIBE_AGENT_INTERRUPTED 6

static const char *TAG = "vibe";

typedef struct {
    bsp_btn_t btn;
    bsp_btn_ev_t ev;
    bool navigation;
    uint8_t direction;
} vibe_input_t;
static _Atomic uint8_t s_remote_short_mask;

// ---- 共享状态（mutex 保护文本与统计；数值字段为不超过 32 位的读写）----
static SemaphoreHandle_t s_state_mux;
static SemaphoreHandle_t s_tx_mux;
static _Atomic uint32_t s_voice_ready_session;
static _Atomic uint32_t s_voice_rejected_session;
static _Atomic bool s_input_overflow;
static _Atomic bool s_host_voice_ready;
static uint32_t s_boot_id;
static _Atomic bool s_audio_ready;
static volatile uint8_t s_codex_state = VIBE_AGENT_UNKNOWN;
static volatile uint8_t s_agent_kind; // 0=Codex, 1=WorkBuddy
static _Atomic bool s_link_acked = false;
static _Atomic uint32_t s_last_downlink_ms = 0;
static _Atomic uint8_t s_voice_active = 0; // 1 = 录音中
static char s_codex_text[32];
static char s_last_error[64];
static bool s_stats_ready;
static long s_stat_voices, s_stat_seconds, s_stat_turns, s_stat_presses;
static _Atomic uint8_t s_audio_level;
static _Atomic uint32_t s_record_started_ms;
static _Atomic uint32_t s_link_generation;
// 诊断计数
static volatile uint32_t s_rx_bytes, s_rx_frames, s_tx_frames, s_sessions, s_aborts;
static volatile uint32_t s_usb_corrupt;  // vibe_usb_task 里 decoder 的损坏帧数
static volatile uint32_t s_link_dropped; // 发送失败计数（BLE 上多为缓冲满或链路已断）

static QueueHandle_t s_input;
static QueueHandle_t s_ble_packets;
static _Atomic uint32_t s_ble_rx_overflows;

// ---- UI ----
static int s_page_index;

// ---- 发送 ----
// BLE 连上时走 BLE（帧原样搬运，只是语音换成 ADPCM 以匹配带宽）；
// 否则走 USB-Serial-JTAG。两条链路共用同一套 wire 帧。
static int vibe_write_frame(const uint8_t *frame, size_t n)
{
    if (vibe_ble_connected()) return vibe_ble_send(frame, n);
    int offset = 0;
    while (offset < (int)n) {
        int w = usb_serial_jtag_write_bytes(frame + offset, (size_t)n - (size_t)offset, pdMS_TO_TICKS(VIBE_TX_TIMEOUT_MS));
        if (w <= 0) break;
        offset += w;
    }
    return offset == (int)n ? 0 : -1;
}
static int vibe_send(uint8_t type, uint32_t session, uint32_t sequence,
                     const uint8_t *payload, size_t len)
{
    if (!s_tx_mux || !xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(150))) return -1;
    static uint8_t frame[VIBE_WIRE_MAX_FRAME];
    int n = vibe_wire_encode(type, session, sequence, payload, len, frame, sizeof(frame));
    int rc = n > 0 ? vibe_write_frame(frame, (size_t)n) : -1;
    if (rc == 0) s_tx_frames++; else s_link_dropped++;
    xSemaphoreGive(s_tx_mux);
    return rc;
}

static void vibe_set_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    if (xSemaphoreTake(s_state_mux, pdMS_TO_TICKS(50))) {
        vsnprintf(s_last_error, sizeof(s_last_error), fmt, ap);
        xSemaphoreGive(s_state_mux);
    }
    va_end(ap);
}

// UI snapshots are bounded and copied under the state mutex; no I2S reads here.
static void vibe_battery_timer_cb(lv_timer_t *timer)
{
    (void)timer;
    vibe_ui_battery(bsp_battery_soc());
}
static void vibe_ui_refresh(void)
{
    const uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
    vibe_ui_state_t state = {
        .connected = s_link_acked && now - s_last_downlink_ms < 4000,
        .microphone_ready = s_audio_ready, .voice_ready = s_host_voice_ready,
        .recording = s_voice_active, .agent = s_codex_state, .agent_kind = s_agent_kind, .link_kind = vibe_ble_connected() ? 1 : 0,
        .level = s_audio_level, .recording_ms = now - s_record_started_ms,
        .rx_frames = s_rx_frames, .crc_errors = s_usb_corrupt,
        .tx_frames = s_tx_frames, .sessions = s_sessions, .aborts = s_aborts,
        .mtu = vibe_ble_mtu(), .dropped = s_link_dropped,
    };
    vibe_ble_state_t ble_state;
    vibe_ble_status(&ble_state,state.ble_name,sizeof(state.ble_name),&state.ble_error);
    state.ble_state=(uint8_t)ble_state;
    if (!xSemaphoreTake(s_state_mux, 0)) return;
    state.stats_ready = s_stats_ready;
    state.voices = s_stat_voices; state.seconds = s_stat_seconds;
    state.turns = s_stat_turns; state.presses = s_stat_presses;
    snprintf(state.latest_hint, sizeof(state.latest_hint), "%s", s_last_error);
    xSemaphoreGive(s_state_mux);
    vibe_ui_update(&state);
}
static void vibe_ui_refresh_locked(void)
{
    if (bsp_lvgl_lock(10)) {
        vibe_ui_refresh();
        bsp_lvgl_unlock();
    }
}
static void vibe_show_page(int index)
{
    if (!bsp_lvgl_lock(100)) return;
    s_page_index = index;
    vibe_ui_page((unsigned)index);
    vibe_ui_refresh();
    bsp_lvgl_unlock();
}
static void vibe_key_feedback(bsp_btn_t key, bool held)
{
    if (!bsp_lvgl_lock(10)) return;
    vibe_ui_feedback((unsigned)key, held);
    bsp_lvgl_unlock();
}

// ---- 下行包处理（vibe_usb_task 上下文）----
static const char *vibe_codex_title(uint8_t state)
{
    switch (state) {
    case VIBE_AGENT_IDLE: return "等待新任务";
    case VIBE_AGENT_WORKING: return "正在工作";
    case VIBE_AGENT_WAITING: return "等待你的操作";
    case VIBE_AGENT_COMPLETED: return "本轮已结束";
    case VIBE_AGENT_FAILED: return "发生错误";
    case VIBE_AGENT_INTERRUPTED: return "已中断";
    default: return "尚未收到状态";
    }
}

// 从 Mac 的 STATS JSON 里提取整数字段：{"presses":1,"voices":2,...}
static long vibe_json_long(const uint8_t *payload, size_t len, const char *key)
{
    char buf[128];
    size_t n = len < sizeof(buf) - 1 ? len : sizeof(buf) - 1;
    memcpy(buf, payload, n);
    buf[n] = '\0';
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    char *p = strstr(buf, pattern);
    if (!p) {
        return -1;
    }
    return strtol(p + strlen(pattern), NULL, 10);
}

static void vibe_handle_packet(const vibe_wire_packet_t *pkt)
{
    switch (pkt->type) {
    case VIBE_PKT_HELLO_ACK:
        if (pkt->session != s_boot_id || pkt->payload_len != 1 || pkt->payload[0] != VIBE_WIRE_VERSION) break;
        s_link_acked = true;
        s_last_downlink_ms = esp_timer_get_time() / 1000;
        break;
    case VIBE_PKT_KEY_CONFIG:
        if(s_link_acked && pkt->session==s_boot_id && pkt->payload_len==1 && pkt->payload[0]<=3) {
            atomic_store(&s_remote_short_mask,pkt->payload[0]);
            vibe_send(VIBE_PKT_KEY_CONFIG_ACK,s_boot_id,0,pkt->payload,1);
        }
        break;
    case VIBE_PKT_PAGE:
        if(s_link_acked && !s_voice_active && pkt->session==s_boot_id && pkt->payload_len==1 && pkt->payload[0]<=1) {
            vibe_input_t command={.navigation=true,.direction=pkt->payload[0]};
            if(xQueueSend(s_input,&command,0)!=pdTRUE)s_input_overflow=true;
        }
        break;
    case VIBE_PKT_STATE:
        if (pkt->payload_len >= 2 && s_link_acked) {
            s_host_voice_ready = pkt->payload[1] == 1;
            s_codex_state = pkt->payload[0] > VIBE_AGENT_INTERRUPTED ? VIBE_AGENT_UNKNOWN : pkt->payload[0];
            // 第三字节是来源：0=Codex，1=WorkBuddy。旧版 Mac 端只发两字节时按 Codex。
            s_agent_kind = (pkt->payload_len >= 3 && pkt->payload[2] == 1) ? 1 : 0;
            if (xSemaphoreTake(s_state_mux, pdMS_TO_TICKS(50))) {
                snprintf(s_codex_text, sizeof(s_codex_text), "%s", vibe_codex_title(s_codex_state));
                xSemaphoreGive(s_state_mux);
            }
        }
        s_last_downlink_ms = esp_timer_get_time() / 1000;
        break;
    case VIBE_PKT_STATS: {
        long presses = vibe_json_long(pkt->payload, pkt->payload_len, "presses");
        long voices = vibe_json_long(pkt->payload, pkt->payload_len, "voices");
        long seconds = vibe_json_long(pkt->payload, pkt->payload_len, "seconds");
        long turns = vibe_json_long(pkt->payload, pkt->payload_len, "turns");
        if (xSemaphoreTake(s_state_mux, pdMS_TO_TICKS(50))) {
            if (presses >= 0 && voices >= 0 && seconds >= 0 && turns >= 0) {
                s_stat_presses = presses; s_stat_voices = voices;
                s_stat_seconds = seconds; s_stat_turns = turns;
                s_stats_ready = true;
            }
            xSemaphoreGive(s_state_mux);
        }
        s_last_downlink_ms = esp_timer_get_time() / 1000;
        break;
    }
    case VIBE_PKT_VOICE_READY:
        if (pkt->payload_len == 0 && pkt->session != 0 && s_link_acked) s_voice_ready_session = pkt->session;
        break;
    case VIBE_PKT_ERROR:
        s_voice_rejected_session = pkt->session;
        if (pkt->payload_len > 0) {
            size_t n = pkt->payload_len < sizeof(s_last_error) - 1 ? pkt->payload_len : sizeof(s_last_error) - 1;
            if (xSemaphoreTake(s_state_mux, pdMS_TO_TICKS(50))) {
                if (n < pkt->payload_len) {
                    while (n > 0 && (pkt->payload[n] & 0xC0) == 0x80) n--;
                }
                memcpy(s_last_error, pkt->payload, n);
                s_last_error[n] = '\0';
                xSemaphoreGive(s_state_mux);
            }
        }
        break;
    default:
        break;
    }
}

// BLE 与 USB 共用同一个下行处理：帧格式一致，链路无关。
static void vibe_ble_packet(const vibe_wire_packet_t *packet, void *arg)
{
    (void)arg;
    if(!s_ble_packets || xQueueSend(s_ble_packets,packet,0)!=pdTRUE) {
        atomic_fetch_add(&s_ble_rx_overflows,1);
        s_link_dropped++;atomic_fetch_add(&s_link_generation,1);s_link_acked=false;s_host_voice_ready=false;
    }
}

static void vibe_send_hello(void)
{
    int soc = bsp_battery_soc();
    uint8_t payload[13] = {VIBE_WIRE_VERSION, (uint8_t)(soc < 0 ? 255 : soc), s_audio_ready ? 1 : 0};
    memcpy(payload + 3, "VibeKey/2", 9);
    payload[12]=1; // supports configurable short/long gestures
    vibe_send(VIBE_PKT_HELLO, s_boot_id, 0, payload, sizeof(payload));
}

// 链路诊断：Mac 端靠它判断蓝牙是否真的扛得住（丢帧是唯一硬证据）。
static void vibe_send_diag(void)
{
    const bool ble = vibe_ble_connected();
    const uint16_t mtu = ble ? vibe_ble_mtu() : 0;
    uint32_t counts[3] = {s_tx_frames, s_rx_frames, s_link_dropped};
    uint8_t payload[15] = {(uint8_t)(ble ? 1 : 0), (uint8_t)(mtu & 0xFF), (uint8_t)(mtu >> 8)};
    for (int i = 0; i < 3; i++) {
        for (int b = 0; b < 4; b++) payload[3 + i * 4 + b] = (uint8_t)(counts[i] >> (8 * b));
    }
    vibe_send(VIBE_PKT_DIAG, s_boot_id, 0, payload, sizeof(payload));
}

static void vibe_usb_task(void *arg)
{
    (void)arg;
    static vibe_wire_decoder_t decoder;
    vibe_wire_decoder_reset(&decoder);
    static uint8_t rx[VIBE_USB_RX_BUF];
    static vibe_wire_packet_t pkt;

    TickType_t wake = xTaskGetTickCount();
    const TickType_t fast = pdMS_TO_TICKS(2000);   // 未握手前 2 秒一次 HELLO
    const TickType_t slow = pdMS_TO_TICKS(1000);  // 握手后每秒刷新状态/统计

    vibe_send_hello();
    for (;;) {
        while(s_ble_packets && xQueueReceive(s_ble_packets,&pkt,0)==pdTRUE) { s_rx_frames++;vibe_handle_packet(&pkt); }
        int n = usb_serial_jtag_read_bytes(rx, sizeof(rx), pdMS_TO_TICKS(20));
        if (n > 0) {
            s_rx_bytes += (uint32_t)n;
            uint32_t observed_corrupt = decoder.corrupt;
            vibe_wire_decoder_feed(&decoder, rx, (size_t)n);
            int r;
            do {
                r = vibe_wire_decoder_next(&decoder, &pkt);
                // Invalidate before dispatching a later recovered ACK. The generation
                // also aborts an active voice even if re-handshake wins the task race.
                if (decoder.corrupt != observed_corrupt) {
                    observed_corrupt = decoder.corrupt;
                    s_usb_corrupt = decoder.corrupt;
                    atomic_fetch_add(&s_link_generation, 1);
                    s_link_acked = false; s_host_voice_ready = false;atomic_store(&s_remote_short_mask,0);
                    vibe_set_error("曾有 USB 校验异常");
                }
                if (r == 1) { s_rx_frames++; vibe_handle_packet(&pkt); }
            } while (r != 0);

        }
        if ((uint32_t)(esp_timer_get_time() / 1000) - s_last_downlink_ms > 4000) {
            s_link_acked = false;
            atomic_store(&s_remote_short_mask,0);
            s_host_voice_ready = false;
            s_codex_state = VIBE_AGENT_UNKNOWN;
            if (xSemaphoreTake(s_state_mux, 0)) {
                snprintf(s_codex_text, sizeof(s_codex_text), "%s", vibe_codex_title(VIBE_AGENT_UNKNOWN));
                xSemaphoreGive(s_state_mux);
            }
        }
        vibe_ui_refresh_locked();
        if (xTaskGetTickCount() - wake >= (s_link_acked ? slow : fast)) {
            wake = xTaskGetTickCount();
            vibe_send_hello();
            vibe_send_diag();
        }
    }
}

// ---- 语音会话（vibe_task 上下文）----


static bool vibe_audio_prepare(void)
{
    if (s_audio_ready) {
        return true;
    }
    if (bsp_audio_init() != ESP_OK) {
        vibe_set_error("音频初始化失败");
        return false;
    }
    if (bsp_audio_set_format(VIBE_SAMPLE_HZ, VIBE_SAMPLE_BITS, VIBE_CHANNELS) != ESP_OK) {
        vibe_set_error("音频格式设置失败");
        return false;
    }
    s_audio_ready = true;
    return true;
}

// 一段 640 字节 PCM16 = 320 样本，正好编成一帧 160 字节 ADPCM。
static int vibe_send_audio(uint32_t session, uint32_t sequence, const uint8_t *pcm,
                           bool compressed, vibe_adpcm_state_t *state, uint8_t *scratch)
{
    if (!compressed) return vibe_send(VIBE_PKT_AUDIO, session, sequence, pcm, VIBE_AUDIO_CHUNK);
    static int16_t samples[VIBE_AUDIO_CHUNK / 2];
    memcpy(samples, pcm, VIBE_AUDIO_CHUNK);
    vibe_adpcm_encode(samples, VIBE_AUDIO_CHUNK / 2, state, scratch);
    return vibe_send(VIBE_PKT_AUDIO_ADPCM, session, sequence, scratch, VIBE_ADPCM_FRAME_BYTES);
}

static void vibe_voice_session(void)
{
    // Bound first-word buffering while the Mac prepares its audio route and trigger.
    static uint8_t pending[16][VIBE_AUDIO_CHUNK];
    static uint8_t pcm[VIBE_AUDIO_CHUNK];
    uint32_t session = esp_random();
    if (session == 0) session = 1;
    uint32_t seq = 0;
    unsigned count = 0;
    const uint32_t started = (uint32_t)(esp_timer_get_time() / 1000);
    bool released = false, aborted = false, tail_captured = false;
    uint8_t abort_reason = 0;
    const uint32_t ble_overflows = atomic_load(&s_ble_rx_overflows);
    const uint32_t link_generation = s_link_generation;
    // 整段录音固定用一种编码：中途换链路一律按中断处理，绝不把两段拼起来。
    const bool compressed = vibe_ble_connected();
    uint8_t adpcm[VIBE_ADPCM_FRAME_BYTES];
    vibe_adpcm_state_t adpcm_state;
    vibe_adpcm_reset(&adpcm_state);
    s_voice_ready_session = 0;
    s_voice_rejected_session = 0;
    s_sessions++;
    uint8_t down[2] = {2, 1};
    if (vibe_send(VIBE_PKT_BUTTON, session, 0, down, sizeof(down)) != 0) return;
    s_audio_level = 0; s_record_started_ms = started;
    s_voice_active = 1;
    vibe_ui_refresh_locked();
    for (;;) {
        vibe_input_t in;
        while (xQueueReceive(s_input, &in, 0)) {
            if (!in.navigation && in.btn == BSP_BTN_OK && in.ev == BSP_BTN_RELEASE) released = true;
        }
        if (atomic_exchange(&s_input_overflow, false)) abort_reason = 1;
        else if (atomic_load(&s_ble_rx_overflows) != ble_overflows) abort_reason = 2;
        else if (compressed && !vibe_ble_connected()) abort_reason = 5;
        else if (!s_link_acked || s_link_generation != link_generation) abort_reason = 3;
        else if (s_voice_rejected_session == session) abort_reason = 4;
        if (abort_reason) { aborted = true; break; }
        if (released && !tail_captured) {
            // Consume one final I2S block after RELEASE; never flush normal tail samples.
            if (count == 16 || bsp_audio_read(pending[count], VIBE_AUDIO_CHUNK) != ESP_OK) {
                abort_reason = 6; aborted = true;
                break;
            }
            count++;
            tail_captured = true;
        }
        if (s_voice_ready_session == session) {
            for (unsigned i = 0; i < count; i++) {
                if (vibe_send_audio(session, seq++, pending[i], compressed, &adpcm_state, adpcm) != 0) { abort_reason = 8; aborted = true; break; }
            }
            count = 0;
            if (aborted || released) break;
        } else if ((uint32_t)(esp_timer_get_time() / 1000) - started > 300 || count == 16) {
            vibe_set_error("电脑语音准备超时");
            abort_reason = 7; aborted = true;
            break;
        }
        if (released) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
        if (bsp_audio_read(pcm, VIBE_AUDIO_CHUNK) != ESP_OK) {
            vibe_set_error("麦克风读取失败"); abort_reason = 6; aborted = true; break;
        }
        s_audio_level = vibe_pcm_level(pcm, sizeof(pcm));
        if (s_voice_ready_session == session) {
            // READY can arrive during the blocking I2S read. Preserve pending-first order.
            for (unsigned i = 0; i < count; i++) {
                if (vibe_send_audio(session, seq++, pending[i], compressed, &adpcm_state, adpcm) != 0) { abort_reason = 8; aborted = true; break; }
            }
            count = 0;
            if (aborted) break;
            if (vibe_send_audio(session, seq++, pcm, compressed, &adpcm_state, adpcm) != 0) {
                vibe_set_error(compressed ? "蓝牙发送超时" : "USB 发送超时"); abort_reason = 8; aborted = true; break;
            }
        } else {
            memcpy(pending[count++], pcm, sizeof(pcm));
        }
    }
    uint8_t up[2] = {2, 0};
    vibe_send(VIBE_PKT_BUTTON, session, 0, up, sizeof(up));
    if (aborted) {
        s_aborts++;
        vibe_send(VIBE_PKT_VOICE_ABORT, session, seq, &abort_reason, 1);
    } else {
        vibe_send(VIBE_PKT_VOICE_END, session, seq, NULL, 0);
    }
    s_voice_active = 0; s_audio_level = 0;
    vibe_ui_refresh_locked();
}

// ---- 输入分发 ----
static void vibe_button_cb(bsp_btn_t btn, bsp_btn_ev_t ev, void *user)
{
    (void)user;
    // 按键回调只入队（共享 esp_timer 任务上下文，禁止重活）。
    if (ev != BSP_BTN_PRESS && ev != BSP_BTN_RELEASE && ev != BSP_BTN_CLICK && ev != BSP_BTN_LONG) return;
    vibe_input_t in = {.btn = btn, .ev = ev};
    if (xQueueSend(s_input, &in, 0) != pdTRUE) s_input_overflow = true;
}

static void vibe_task(void *arg)
{
    (void)arg;
    vibe_audio_prepare();
    vibe_input_t in;
    static uint8_t idle_pcm[VIBE_AUDIO_CHUNK];
    for (;;) {
        if (xQueueReceive(s_input, &in, pdMS_TO_TICKS(1)) != pdTRUE) {
            // Keep the I2S input warm. Idle audio is discarded, never sent or saved.
            if (s_audio_ready) (void)bsp_audio_read(idle_pcm, sizeof(idle_pcm));
            else vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        if(in.navigation) {
            vibe_show_page(in.direction?vibe_page_next((unsigned)s_page_index):vibe_page_previous((unsigned)s_page_index));
            continue;
        }
        if (in.ev == BSP_BTN_PRESS) vibe_key_feedback(in.btn, false);
        switch (vibe_input_action((unsigned)in.btn, (unsigned)in.ev)) {
        case VIBE_INPUT_PREVIOUS:
        case VIBE_INPUT_NEXT: {
            bool remote=s_link_acked&&vibe_short_remote((unsigned)in.btn,atomic_load(&s_remote_short_mask));
            if(!remote)vibe_show_page(in.btn==BSP_BTN_UP?vibe_page_previous((unsigned)s_page_index):vibe_page_next((unsigned)s_page_index));
            if(s_link_acked) {
                const uint8_t gesture[]={(uint8_t)(in.btn==BSP_BTN_UP?1:3),0,remote?1:0};
                vibe_send(VIBE_PKT_KEY_GESTURE,s_boot_id,0,gesture,sizeof(gesture));
            }
            break;
        }
        case VIBE_INPUT_ACTION_UP:
        case VIBE_INPUT_ACTION_DOWN:
            vibe_key_feedback(in.btn, true);
            if (s_link_acked) {
                const uint8_t gesture[]={(uint8_t)(in.btn==BSP_BTN_UP?1:3),1,1};
                vibe_send(VIBE_PKT_KEY_GESTURE,s_boot_id,0,gesture,sizeof(gesture));
            }
            break;
        case VIBE_INPUT_VOICE:
            if (!s_voice_active && s_audio_ready && s_link_acked && s_host_voice_ready) {
                vibe_voice_session();
            }
            break;
        default: break;
        }
    }
}

// ---- 入口 ----
void vibe_app_start(void)
{
    s_state_mux = xSemaphoreCreateMutex();
    s_tx_mux = xSemaphoreCreateMutex();
    s_input = xQueueCreate(32, sizeof(vibe_input_t));
    assert(s_state_mux && s_tx_mux && s_input);
    s_boot_id = esp_random();
    if (!s_boot_id) s_boot_id = 1;
    usb_serial_jtag_driver_config_t cfg = {.rx_buffer_size = 2048, .tx_buffer_size = VIBE_USB_TX_BUF};
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) return;

    if (bsp_display_init() != ESP_OK) {
        ESP_LOGE(TAG, "display init failed");
        return;
    }
    bsp_display_backlight(70);
    if (bsp_lvgl_init() == NULL) {
        ESP_LOGE(TAG, "lvgl init failed");
        return;
    }
    if (bsp_lvgl_lock(500)) {
        lv_obj_t *root = lv_scr_act();
        lv_obj_set_style_bg_color(root, lv_color_hex(0x101820), LV_PART_MAIN | LV_STATE_DEFAULT);
        vibe_ui_create(root);
        lv_timer_create(vibe_battery_timer_cb, 5000, NULL);
        bsp_lvgl_unlock();
    }
    // 电量计不可用只是降级显示 "--"，不阻塞应用。
    bsp_battery_init();
    if (bsp_button_init(vibe_button_cb, NULL) != ESP_OK) {
        if (bsp_lvgl_lock(100)) {
            vibe_set_error("按键初始化失败");
            vibe_ui_refresh();
            bsp_lvgl_unlock();
        }
        return;
    }

    s_codex_state = VIBE_AGENT_UNKNOWN;
    snprintf(s_codex_text, sizeof(s_codex_text), "尚未收到状态");

    s_ble_packets=xQueueCreate(VIBE_BLE_DOWNLINK_CAPACITY,sizeof(vibe_wire_packet_t));
    if(s_ble_packets) { vibe_ble_set_sink(vibe_ble_packet,NULL);vibe_ble_start(); }
    else { vibe_set_error("蓝牙初始化失败"); }

    if (xTaskCreate(vibe_task, "vibe", VIBE_TASK_STACK, NULL, 5, NULL) != pdPASS ||
        xTaskCreate(vibe_usb_task, "vibe_usb", VIBE_USB_STACK, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "task create failed");
    }
}

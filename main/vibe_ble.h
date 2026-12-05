// main/vibe_ble.h —— Vibe Key BLE 传输层（设备作 peripheral）。
//
// BLE 只当管道：wire 帧（含 CRC32、session、sequence）原样搬运，协议零改动。
// 因此 USB 与 BLE 可以互换，Mac 端换成 BleTransport 即可，上层逻辑不变。
//
// 为什么语音在 BLE 上要换成 ADPCM：见 vibe_adpcm.h。简言之 16kHz/PCM16 是
// 256 kbps，BLE 吃不下；4-bit ADPCM 是 64 kbps，且 160+18=178 字节小于默认
// ATT MTU 净荷上限（182），一帧正好一个 notification，不需要分片。
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "vibe_wire.h"

// 启动 NimBLE host、注册 GATT 服务并开始广播。重复调用无副作用。
void vibe_ble_start(void);

// 有 central 连上并且订阅了 TX 通知（此时才认为链路可用）。
bool vibe_ble_connected(void);
// 当前协商出的 ATT MTU；未连接返回 0。
uint16_t vibe_ble_mtu(void);

// 发送一整帧 wire 帧。返回 0 成功；-1 表示未就绪、超过 MTU 或发送失败。
int vibe_ble_send(const uint8_t *frame, size_t len);

// 收到一帧完整下行帧时的回调（在 NimBLE host 任务上下文调用，别做重活）。
void vibe_ble_set_sink(void (*sink)(const vibe_wire_packet_t *packet, void *arg), void *arg);

// 诊断计数：成功发出的帧、收到的帧、被丢弃的帧（超 MTU 或发送失败）。
void vibe_ble_counters(uint32_t *tx, uint32_t *rx, uint32_t *dropped);

// Host-to-UI snapshot; safe to read from the application's LVGL refresh task.
typedef enum { VIBE_BLE_STARTING, VIBE_BLE_DISCOVERABLE, VIBE_BLE_LINKING,
               VIBE_BLE_READY, VIBE_BLE_UNAVAILABLE } vibe_ble_state_t;
void vibe_ble_status(vibe_ble_state_t *state, char *name, size_t capacity, int *error);

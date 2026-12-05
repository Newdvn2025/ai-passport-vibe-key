#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

typedef struct {
    bool connected, microphone_ready, voice_ready, recording;
    uint8_t ble_state;
    int ble_error;
    char ble_name[24];
    uint8_t agent, level, agent_kind; // agent_kind: 0=Codex, 1=WorkBuddy
    uint8_t link_kind; // 0=USB, 1=蓝牙
    uint16_t mtu;      // 蓝牙 ATT MTU（USB 为 0）
    uint32_t dropped;  // 链路发送失败/丢帧计数
    uint32_t recording_ms, rx_frames, crc_errors, tx_frames, sessions, aborts;
    bool stats_ready;
    long voices, seconds, turns, presses;
    char latest_hint[64];
} vibe_ui_state_t;
// All calls, including feedback, belong to LVGL context or require bsp_lvgl_lock.
void vibe_ui_create(lv_obj_t *root);
void vibe_ui_update(const vibe_ui_state_t *state);
void vibe_ui_battery(int soc);
void vibe_ui_page(unsigned index);
void vibe_ui_feedback(unsigned key, bool held);

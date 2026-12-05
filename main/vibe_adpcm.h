// main/vibe_adpcm.h —— IMA ADPCM 4-bit 语音压缩（纯 C，无 ESP-IDF 依赖，可主机测试）。
//
// 为什么需要它：USB-Serial-JTAG 吃得下 16kHz/PCM16 的 256 kbps，BLE 吃不下。
// 4-bit ADPCM 把 320 样本（20 ms）压成 160 字节 → 64 kbps，与蓝牙免提
// (mSBC) 的宽带语音同一档位；160 字节净荷 + 18 字节帧头 = 178 字节，
// 小于默认 ATT MTU 的净荷上限（182），一次 notification 就能装下一整帧，
// 不需要分片，也就没有分片乱序造成的音频空洞。
//
// 与 Mac 端 VibeKeyCore/ADPCM.swift 逐位对齐：两侧共用同一套步长表与
// 索引调整表，主机测试用同一组向量双向校验。
#pragma once

#include <stddef.h>
#include <stdint.h>

// 20 ms @16kHz = 320 样本 → 160 字节。
#define VIBE_ADPCM_FRAME_SAMPLES 320
#define VIBE_ADPCM_FRAME_BYTES (VIBE_ADPCM_FRAME_SAMPLES / 2)

// 编解码状态。每个语音会话开始时复位，Mac 端同步复位：一旦丢包，序列校验
// 会判中断，不会带着错误状态继续解下去。
typedef struct {
    int16_t predictor;
    uint8_t index; // 步长表下标 0..88
} vibe_adpcm_state_t;

void vibe_adpcm_reset(vibe_adpcm_state_t *state);

// 编码：count 个 int16 样本 → (count+1)/2 字节；低半字节放第 0 个样本。
// 状态就地推进，便于流式逐包编码。
void vibe_adpcm_encode(const int16_t *samples, size_t count,
                       vibe_adpcm_state_t *state, uint8_t *out);

// 解码：count 字节 → count*2 个 int16 样本。
void vibe_adpcm_decode(const uint8_t *bytes, size_t count,
                       vibe_adpcm_state_t *state, int16_t *out);

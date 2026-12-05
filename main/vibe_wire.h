// main/vibe_wire.h —— Vibe Key 串口线协议编解码（纯 C，无 ESP-IDF 依赖，可主机测试）。
// 与 Mac 端 VibeKeyCore/Wire.swift 逐字节对应；帧格式见
// ../../Vibe-Key/protocol/vibe-key-protocol.md（本仓库外的产品协议文档）。
#pragma once

#include <stddef.h>
#include <stdint.h>

// 帧头：0x56 0x4B 'V''K'，版本 1。
#define VIBE_WIRE_MAGIC0 0x56
#define VIBE_WIRE_MAGIC1 0x4B
#define VIBE_WIRE_VERSION 0x01
// 帧固定开销：magic(3) + type(1) + len(2) + session(4) + seq(4) + crc32(4)。
#define VIBE_WIRE_OVERHEAD 18
#define VIBE_WIRE_MAX_PAYLOAD 1024
#define VIBE_WIRE_MAX_FRAME (VIBE_WIRE_OVERHEAD + VIBE_WIRE_MAX_PAYLOAD)

// 包类型。0x01–0x0F 设备→Mac，0x10–0x1F Mac→设备。
#define VIBE_PKT_HELLO 0x01       // 设备上线：payload [版本, 电量%(255=未知)]
#define VIBE_PKT_BUTTON 0x02      // payload [键(1=上,2=录音,3=下), 1=按下/0=松开]
#define VIBE_PKT_AUDIO 0x03       // PCM16 单声道 16kHz，payload ≤ 640
#define VIBE_PKT_AUDIO_ADPCM 0x06 // IMA ADPCM 4-bit 16kHz：320 样本 → 160 字节（BLE 用）
#define VIBE_PKT_DIAG 0x07        // 链路诊断：payload [链路 u8, MTU u16 LE, 已发帧 u32, 已收帧 u32, 丢帧 u32]
#define VIBE_PKT_VOICE_END 0x04   // 正常结束，seq = 下一个期望序号
#define VIBE_PKT_VOICE_ABORT 0x05 // 设备侧中止
#define VIBE_PKT_KEY_GESTURE 0x08 // [key 1/3, gesture 0=short/1=long, host-handled 0/1], session=boot
#define VIBE_PKT_KEY_CONFIG_ACK 0x09 // [remote-short mask], session=boot
#define VIBE_PKT_KEY_CONFIG 0x14 // host [remote-short mask bits0=up,1=down], session=boot
#define VIBE_PKT_PAGE 0x15 // host [0=previous,1=next], session=boot
#define VIBE_PKT_STATE 0x10       // Mac → 设备：payload [AgentState]
#define VIBE_PKT_HELLO_ACK 0x11   // Mac → 设备：payload [版本]
#define VIBE_PKT_VOICE_READY 0x13 // Mac audio route and trigger ready; session must match
#define VIBE_PKT_STATS 0x12       // Mac → 设备：payload UTF8 JSON
#define VIBE_PKT_ERROR 0x1F       // Mac → 设备：payload UTF8 原因

typedef struct {
    uint8_t type;
    uint32_t session;
    uint32_t sequence;
    uint16_t payload_len;
    uint8_t payload[VIBE_WIRE_MAX_PAYLOAD];
} vibe_wire_packet_t;

// CRC32（与 Mac 端 crc32 相同：reflected 多项式 0xEDB88320，初值/终值取反）。
uint32_t vibe_wire_crc32(const uint8_t *data, size_t len);

// 编码一帧写入 out，返回总字节数；payload 超长或容量不足返回 -1。
int vibe_wire_encode(uint8_t type, uint32_t session, uint32_t sequence,
                     const uint8_t *payload, size_t len, uint8_t *out, size_t cap);

typedef struct {
    uint8_t buf[VIBE_WIRE_MAX_FRAME * 2];
    size_t len;
    uint32_t corrupt; // CRC/超长帧计数（重同步丢字节不计，与 Mac 端一致）
} vibe_wire_decoder_t;

void vibe_wire_decoder_reset(vibe_wire_decoder_t *d);
// 追加原始字节。溢出保护：放不下时丢弃全部内容等待重新同步。
void vibe_wire_decoder_feed(vibe_wire_decoder_t *d, const uint8_t *data, size_t n);
// 取出下一帧：1=取到（写入 *out），0=暂无完整帧且未发现损坏，-1=未取到帧但本次
// 调用丢弃了损坏帧（CRC 失败或长度超限，已重新同步，可继续调用；计数见 d->corrupt）。
// 帧头不匹配只丢字节重新同步、不计损坏，与 Mac 端一致。
int vibe_wire_decoder_next(vibe_wire_decoder_t *d, vibe_wire_packet_t *out);

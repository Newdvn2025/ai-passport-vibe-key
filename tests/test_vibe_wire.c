// tests/test_vibe_wire.c —— 线协议主机测试：编解码回环、字节级分片、
// 噪声重同步、损坏帧计数、CRC 已知向量。与 Mac 端 CoreTests 语义对应。
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "vibe_wire.h"

static void test_roundtrip(void)
{
    uint8_t frame[VIBE_WIRE_MAX_FRAME];
    const uint8_t payload[] = {1, 2, 3, 4};
    int n = vibe_wire_encode(VIBE_PKT_AUDIO, 42, 9, payload, sizeof(payload), frame, sizeof(frame));
    assert(n > 0);
    assert((size_t)n == VIBE_WIRE_OVERHEAD + sizeof(payload));

    vibe_wire_decoder_t d;
    vibe_wire_decoder_reset(&d);
    vibe_wire_packet_t out;
    // 字节级分片 + 前置噪声（模拟 ROM 启动 banner）。
    vibe_wire_decoder_feed(&d, (const uint8_t *)"boot noise", 10);
    for (int i = 0; i < n; i++) {
        vibe_wire_decoder_feed(&d, frame + i, 1);
        int r = vibe_wire_decoder_next(&d, &out);
        assert(r == 0 || (r == 1 && i == n - 1));
    }
    assert(out.type == VIBE_PKT_AUDIO);
    assert(out.session == 42);
    assert(out.sequence == 9);
    assert(out.payload_len == sizeof(payload));
    assert(memcmp(out.payload, payload, sizeof(payload)) == 0);
    assert(d.corrupt == 0);
    printf("roundtrip OK\n");
}

static void test_corruption(void)
{
    uint8_t frame[VIBE_WIRE_MAX_FRAME];
    const uint8_t payload[] = {0xaa, 0xbb};
    int n = vibe_wire_encode(VIBE_PKT_VOICE_END, 7, 3, payload, sizeof(payload), frame, sizeof(frame));
    assert(n > 0);

    vibe_wire_decoder_t d;
    vibe_wire_decoder_reset(&d);
    vibe_wire_packet_t out;
    vibe_wire_decoder_feed(&d, frame, (size_t)n);
    // 篡改 payload 一个字节 → CRC 失败 → 计一个损坏帧、丢 1 字节重同步。
    d.buf[14] ^= 1;
    assert(vibe_wire_decoder_next(&d, &out) == -1);
    assert(d.corrupt == 1);
    // 剩余字节在同步掉噪声后应不产出完整帧。
    while (vibe_wire_decoder_next(&d, &out) == 1) { assert(0); }
    // 再喂一帧好数据应能正常解出（损坏后恢复）。
    vibe_wire_decoder_feed(&d, frame, (size_t)n);
    assert(vibe_wire_decoder_next(&d, &out) == 1);
    assert(out.session == 7);
    printf("corruption OK\n");
}

static void test_oversize(void)
{
    vibe_wire_decoder_t d;
    vibe_wire_decoder_reset(&d);
    vibe_wire_packet_t out;
    uint8_t frame[VIBE_WIRE_MAX_FRAME];
    int n = vibe_wire_encode(VIBE_PKT_STATE, 0, 0, NULL, 0, frame, sizeof(frame));
    assert(n == VIBE_WIRE_OVERHEAD);
    // 篡改长度字段为超限值 0xFFFF → 计损坏。
    frame[4] = 0xff;
    frame[5] = 0xff;
    vibe_wire_decoder_feed(&d, frame, (size_t)n);
    assert(vibe_wire_decoder_next(&d, &out) == -1);
    assert(d.corrupt >= 1);
    printf("oversize OK\n");
}

static void test_encode_limits(void)
{
    uint8_t out[VIBE_WIRE_MAX_FRAME];
    uint8_t big[VIBE_WIRE_MAX_PAYLOAD + 1] = {0};
    assert(vibe_wire_encode(VIBE_PKT_AUDIO, 1, 0, big, sizeof(big), out, sizeof(out)) == -1);
    assert(vibe_wire_encode(VIBE_PKT_AUDIO, 1, 0, big, 16, out, 16) == -1); // 容量不足
    assert(vibe_wire_encode(VIBE_PKT_ERROR, 0, 0, NULL, 0, out, sizeof(out)) == VIBE_WIRE_OVERHEAD);
    printf("limits OK\n");
}

static void test_crc_vector(void)
{
    // 与 Mac 端 CoreTests 使用同一已知向量。
    assert(vibe_wire_crc32((const uint8_t *)"123456789", 9) == 0xcbf43926u);
    assert(vibe_wire_crc32(NULL, 0) == 0x00000000u);
    printf("crc OK\n");
}

static void test_coalesced_maximum_frames(void)
{
    uint8_t a[VIBE_WIRE_MAX_FRAME], b[VIBE_WIRE_MAX_FRAME];
    uint8_t payload[VIBE_WIRE_MAX_PAYLOAD];
    memset(payload, 0x5a, sizeof(payload));
    int n = vibe_wire_encode(VIBE_PKT_STATS, 1, 0, payload, sizeof(payload), a, sizeof(a));
    int m = vibe_wire_encode(VIBE_PKT_STATS, 2, 0, payload, sizeof(payload), b, sizeof(b));
    assert(n == VIBE_WIRE_MAX_FRAME && m == n);
    vibe_wire_decoder_t d; vibe_wire_packet_t out;
    vibe_wire_decoder_reset(&d);
    vibe_wire_decoder_feed(&d, a, 10);
    assert(vibe_wire_decoder_next(&d, &out) == 0);
    vibe_wire_decoder_feed(&d, a + 10, (size_t)n - 10);
    vibe_wire_decoder_feed(&d, b, (size_t)m);
    assert(vibe_wire_decoder_next(&d, &out) == 1 && out.session == 1);
    assert(vibe_wire_decoder_next(&d, &out) == 1 && out.session == 2);
    assert(d.corrupt == 0);
}

// Corruption and a recovered valid ACK can be delivered in the same read.
// The caller must inspect the counter even when next() returns a good packet.
static void test_bad_then_good_same_read(void)
{
    uint8_t stream[128];
    const uint8_t payload[] = {1};
    int bad = vibe_wire_encode(VIBE_PKT_STATE, 0, 0, payload, 1, stream, sizeof(stream));
    stream[14] ^= 1;
    int good = vibe_wire_encode(VIBE_PKT_HELLO_ACK, 99, 0, payload, 1, stream+bad, sizeof(stream)-(size_t)bad);
    vibe_wire_decoder_t d; vibe_wire_packet_t out;
    vibe_wire_decoder_reset(&d);
    vibe_wire_decoder_feed(&d, stream, (size_t)(bad+good));
    assert(vibe_wire_decoder_next(&d, &out) == 1);
    assert(d.corrupt == 1 && out.type == VIBE_PKT_HELLO_ACK && out.session == 99);
    // Overflow is visible immediately after feed, before next is called.
    uint8_t noise[sizeof(d.buf)+1]; memset(noise, 0, sizeof(noise));
    vibe_wire_decoder_feed(&d, noise, sizeof(noise));
    assert(d.corrupt == 2);
}

int main(void)
{
    test_roundtrip();
    test_corruption();
    test_oversize();
    test_encode_limits();
    test_crc_vector();
    test_coalesced_maximum_frames();
    test_bad_then_good_same_read();
    printf("test_vibe_wire: all OK\n");
    return 0;
}

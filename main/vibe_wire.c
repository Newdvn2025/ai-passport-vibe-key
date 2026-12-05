// main/vibe_wire.c —— 线协议实现。注释见同名头文件。
#include "vibe_wire.h"

#include <string.h>

uint32_t vibe_wire_crc32(const uint8_t *data, size_t len)
{
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        c ^= data[i];
        for (int k = 0; k < 8; k++) {
            c = (c >> 1) ^ ((c & 1u) ? 0xedb88320u : 0u);
        }
    }
    return ~c;
}

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)(v >> 8);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}

static uint16_t get_le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int vibe_wire_encode(uint8_t type, uint32_t session, uint32_t sequence,
                     const uint8_t *payload, size_t len, uint8_t *out, size_t cap)
{
    if (len > VIBE_WIRE_MAX_PAYLOAD) {
        return -1;
    }
    size_t total = VIBE_WIRE_OVERHEAD + len;
    if (cap < total) {
        return -1;
    }
    out[0] = VIBE_WIRE_MAGIC0;
    out[1] = VIBE_WIRE_MAGIC1;
    out[2] = VIBE_WIRE_VERSION;
    out[3] = type;
    put_le16(out + 4, (uint16_t)len);
    put_le32(out + 6, session);
    put_le32(out + 10, sequence);
    if (len > 0) {
        memcpy(out + 14, payload, len);
    }
    put_le32(out + 14 + len, vibe_wire_crc32(out, 14 + len));
    return (int)total;
}

void vibe_wire_decoder_reset(vibe_wire_decoder_t *d)
{
    d->len = 0;
    d->corrupt = 0;
}

// 丢掉缓冲最前面的 1 字节并重新同步。
static void drop_one(vibe_wire_decoder_t *d)
{
    d->len--;
    memmove(d->buf, d->buf + 1, d->len);
}

void vibe_wire_decoder_feed(vibe_wire_decoder_t *d, const uint8_t *data, size_t n)
{
    if (n == 0) {
        return;
    }
    size_t room = sizeof(d->buf) - d->len;
    if (n > room) {
        // 超出容纳能力：没有合法帧能横跨这么大的噪声，整段丢弃重新同步。
        d->len = 0;
        d->corrupt++;
        if (n > sizeof(d->buf)) {
            data += n - sizeof(d->buf);
            n = sizeof(d->buf);
        }
    }
    memcpy(d->buf + d->len, data, n);
    d->len += n;
}

int vibe_wire_decoder_next(vibe_wire_decoder_t *d, vibe_wire_packet_t *out)
{
    const uint32_t corrupt_before = d->corrupt;
    while (d->len >= VIBE_WIRE_OVERHEAD) {
        if (d->buf[0] != VIBE_WIRE_MAGIC0 || d->buf[1] != VIBE_WIRE_MAGIC1 ||
            d->buf[2] != VIBE_WIRE_VERSION) {
            drop_one(d); // 噪声重同步，不计损坏
            continue;
        }
        uint16_t plen = get_le16(d->buf + 4);
        if (plen > VIBE_WIRE_MAX_PAYLOAD) {
            drop_one(d);
            d->corrupt++;
            continue;
        }
        size_t total = VIBE_WIRE_OVERHEAD + plen;
        if (d->len < total) {
            break; // 帧尚未收全
        }
        if (vibe_wire_crc32(d->buf, total - 4) != get_le32(d->buf + total - 4)) {
            drop_one(d);
            d->corrupt++;
            continue;
        }
        out->type = d->buf[3];
        out->session = get_le32(d->buf + 6);
        out->sequence = get_le32(d->buf + 10);
        out->payload_len = plen;
        if (plen > 0) {
            memcpy(out->payload, d->buf + 14, plen);
        }
        d->len -= total;
        memmove(d->buf, d->buf + total, d->len);
        return 1; // 取到完整帧；本次调用中若也丢弃过损坏帧，d->corrupt 可查
    }
    // 不足一帧的尾巴：开头不是 magic 就丢弃噪声；以 magic 开头的可能是残缺帧头，保留。
    while (d->len > 0 && d->buf[0] != VIBE_WIRE_MAGIC0) {
        drop_one(d);
    }
    // 没取到完整帧，但本次调用丢弃过损坏帧 → 告知调用方（计数也可见）。
    return d->corrupt > corrupt_before ? -1 : 0;
}

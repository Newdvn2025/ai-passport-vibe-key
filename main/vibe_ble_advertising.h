#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define VIBE_BLE_SERVICE_UUID_BYTES 0x40,0x6b,0x1e,0x2d,0x7c,0x5f,0xa9,0xb3,0x31,0x4f,0x7a,0x8e,0x4b,0x56,0x00,0x00
#define VIBE_BLE_LEGACY_AD_MAX 31u
// Service stays in the primary advertisement for service-filtered scanning.
// Full local name lives in the scan response: 21 bytes + (name length + 2).
static inline size_t vibe_ble_advertisement(uint8_t out[VIBE_BLE_LEGACY_AD_MAX]) {
    static const uint8_t data[]={2,0x01,0x06,17,0x07,VIBE_BLE_SERVICE_UUID_BYTES};
    memcpy(out,data,sizeof(data));return sizeof(data);
}
static inline size_t vibe_ble_scan_response(const char *name,uint8_t out[VIBE_BLE_LEGACY_AD_MAX]) {
    size_t n=strlen(name);if(n>VIBE_BLE_LEGACY_AD_MAX-2)return 0;
    out[0]=(uint8_t)(n+1);out[1]=0x09;memcpy(out+2,name,n);return n+2;
}

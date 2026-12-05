#include <assert.h>
#include <stdio.h>
#include "vibe_ble_advertising.h"
int main(void) {
    uint8_t adv[31],rsp[31];
    size_t n=vibe_ble_advertisement(adv),m=vibe_ble_scan_response("VibeKey-ABCD",rsp);
    assert(n==21&&m==14&&n<=31&&m<=31);
    assert(adv[0]==2&&adv[1]==1&&adv[2]==6);
    assert(adv[3]==17&&adv[4]==7);
    const uint8_t service[]={VIBE_BLE_SERVICE_UUID_BYTES};assert(memcmp(adv+5,service,16)==0);
    assert(rsp[0]==13&&rsp[1]==9&&memcmp(rsp+2,"VibeKey-ABCD",12)==0);
    assert(vibe_ble_scan_response("12345678901234567890123456789",rsp)==31);
    assert(vibe_ble_scan_response("123456789012345678901234567890",rsp)==0);
    puts("BLE service discovery and full-name packet budgets: PASS");
}

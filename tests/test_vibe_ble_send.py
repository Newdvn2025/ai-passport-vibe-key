"""Fault-inject the production BLE sender with a fake NimBLE clock/allocator."""
import os
import re
from pathlib import Path
import shlex
import subprocess
import tempfile
import unittest

class SenderTests(unittest.TestCase):
    def test_downlink_heartbeat_burst_and_real_overflow(self):
        root = Path(__file__).resolve().parents[1]
        source = (root / 'main/vibe_app.c').read_text()
        capacity = int(re.search(r'#define VIBE_BLE_DOWNLINK_CAPACITY (\d+)', source)[1])
        body = source[source.index('static void vibe_ble_packet('):source.index('\nstatic void vibe_send_hello(')]
        harness = r'''
#include <assert.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
typedef struct { int sequence; } vibe_wire_packet_t;
#define pdTRUE 1
static unsigned used,s_link_dropped;
static _Atomic unsigned s_link_generation,s_ble_rx_overflows;
static _Atomic int s_link_acked=1,s_host_voice_ready=1;
static int queue;
static void *s_ble_packets=&queue;
static int xQueueSend(void *q,const vibe_wire_packet_t *p,int wait) {
    (void)q;(void)p;(void)wait;
    if(used==CAPACITY)return 0;
    used++;return pdTRUE;
}
'''.replace('CAPACITY', str(capacity))
        checks = r'''
int main(void) {
    vibe_wire_packet_t packet={0};
    /* A heartbeat can coincide with a ticker and VOICE_READY: 8 controls. */
    for(int i=0;i<8;i++)vibe_ble_packet(&packet,NULL);
    assert(s_ble_rx_overflows==0 && s_link_generation==0 && s_link_acked);
    used=0; /* Application worker drains between bursts. */
    for(int second=0;second<60;second++) {
        for(int i=0;i<8;i++)vibe_ble_packet(&packet,NULL);
        used=0;
    }
    assert(s_link_generation==0 && s_host_voice_ready);
    for(unsigned i=0;i<CAPACITY+1;i++)vibe_ble_packet(&packet,NULL);
    assert(s_ble_rx_overflows==1 && s_link_generation==1);
    assert(!s_link_acked && !s_host_voice_ready && s_link_dropped==1);
}
'''.replace('CAPACITY', str(capacity))
        with tempfile.TemporaryDirectory() as tmp:
            file=Path(tmp)/'queue.c';exe=Path(tmp)/'queue'
            file.write_text(harness+body+checks)
            subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=c11','-Wall','-Wextra','-Werror',str(file),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)

    def test_transient_failure_recovery_and_bounded_abort(self):
        root = Path(__file__).resolve().parents[1]
        source = (root / 'main/vibe_ble.c').read_text()
        body = source[source.index('int vibe_ble_send('):source.index('\nvoid vibe_ble_set_sink(')]
        prelude = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
typedef unsigned TickType_t;
#define pdMS_TO_TICKS(x) (x)
#define BLE_HS_ENOMEM 6
#define BLE_HS_EAGAIN 1
#define BLE_HS_EBUSY 15
struct os_mbuf {int unused;};
static struct os_mbuf buffer;
static unsigned s_dropped,s_tx_frames,ticks,allocations,calls,failures;
static int s_conn_handle,s_tx_handle,error_code;
static bool online=true,allocate=true;
static bool vibe_ble_connected(void){return online;}
static uint16_t ble_att_mtu(int h){(void)h;return 512;}
static TickType_t xTaskGetTickCount(void){return ticks;}
static void vTaskDelay(unsigned delay){ticks+=delay;}
static struct os_mbuf *ble_hs_mbuf_from_flat(const void *p,uint16_t n){(void)p;(void)n;allocations++;return allocate?&buffer:NULL;}
static int ble_gatts_notify_custom(int a,int b,struct os_mbuf *m){(void)a;(void)b;assert(m);calls++;if(failures){failures--;return error_code;}return 0;}
static void reset(void){s_dropped=s_tx_frames=ticks=allocations=calls=failures=0;online=allocate=true;error_code=BLE_HS_ENOMEM;}
'''
        checks = r'''
int main(void){
 uint8_t data[178]={0};
 reset();failures=3;assert(vibe_ble_send(data,sizeof(data))==0);assert(calls==4&&allocations==4&&s_tx_frames==1&&s_dropped==0&&ticks==6);
 reset();failures=1000;assert(vibe_ble_send(data,sizeof(data))==-1);assert(ticks==80&&s_dropped==1&&s_tx_frames==0);
 reset();allocate=false;assert(vibe_ble_send(data,sizeof(data))==-1);assert(ticks==80&&calls==0&&s_dropped==1);
 reset();error_code=99;failures=1;assert(vibe_ble_send(data,sizeof(data))==-1);assert(calls==1&&ticks==0);
 reset();online=false;assert(vibe_ble_send(data,sizeof(data))==-1);assert(calls==0);
 reset();assert(vibe_ble_send(data,512)==-1);assert(allocations==0);
 puts("BLE sender fault injection: recovery/no duplicates/fatal errors/deadline/disconnect/MTU PASS");
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            file=Path(tmp)/'sender.c';exe=Path(tmp)/'sender'
            file.write_text(prelude+body+checks)
            subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=c11','-Wall','-Wextra','-Werror',str(file),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)

if __name__=='__main__':unittest.main()

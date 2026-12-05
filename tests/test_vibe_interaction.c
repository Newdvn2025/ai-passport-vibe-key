#include <assert.h>
#include <stdio.h>
#include "vibe_interaction.h"
int main(void) {
    assert(!vibe_short_remote(0,0));assert(vibe_short_remote(0,1));assert(!vibe_short_remote(1,1));
    assert(vibe_short_remote(1,2));assert(vibe_short_remote(0,3));assert(vibe_short_remote(1,3));assert(!vibe_short_remote(2,3));
    assert(vibe_page_previous(0)==VIBE_PAGE_COUNT-1);
    assert(vibe_page_next(VIBE_PAGE_COUNT-1)==0);
    for(unsigned i=0;i<VIBE_PAGE_COUNT;i++)assert(vibe_page_previous(vibe_page_next(i))==i);
    assert(vibe_input_action(0,1) == VIBE_INPUT_PREVIOUS);
    assert(vibe_input_action(1,1) == VIBE_INPUT_NEXT);
    assert(vibe_input_action(0,3) == VIBE_INPUT_ACTION_UP);
    assert(vibe_input_action(1,3) == VIBE_INPUT_ACTION_DOWN);
    assert(vibe_input_action(2,0) == VIBE_INPUT_VOICE);
    for (unsigned key=0; key<4; key++) {
        assert(vibe_input_action(key,4) == VIBE_INPUT_NONE);
        assert(vibe_input_action(key,2) == VIBE_INPUT_NONE);
    }
    assert(vibe_input_action(2,3) == VIBE_INPUT_NONE);
    assert(vibe_input_action(2,1) == VIBE_INPUT_NONE);
    uint8_t silence[640] = {0};
    assert(vibe_pcm_level(silence,sizeof(silence)) == 0);
    assert(vibe_pcm_level(NULL,0) == 0);
    uint8_t quiet[] = {64,0,192,255};
    assert(vibe_pcm_level(quiet,sizeof(quiet)) == 0);
    uint8_t speech[] = {0xD0,0x07,0x30,0xF8}; // +/-2000
    assert(vibe_pcm_level(speech,sizeof(speech)) > 30);
    uint8_t loud[] = {0,0x80,0xff,0x7f}; // INT16_MIN must not overflow
    assert(vibe_pcm_level(loud,sizeof(loud)) == 100);
    puts("Vibe input gestures and measured audio envelope: PASS");
}

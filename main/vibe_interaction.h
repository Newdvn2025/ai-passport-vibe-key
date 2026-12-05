#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#define VIBE_PAGE_COUNT 5u
static inline unsigned vibe_page_previous(unsigned page) { return (page + VIBE_PAGE_COUNT - 1) % VIBE_PAGE_COUNT; }
static inline unsigned vibe_page_next(unsigned page) { return (page + 1) % VIBE_PAGE_COUNT; }

static inline bool vibe_short_remote(unsigned key, unsigned mask) { return key<2 && (mask & (1u<<key))!=0; }

typedef enum { VIBE_INPUT_NONE, VIBE_INPUT_PREVIOUS, VIBE_INPUT_NEXT,
               VIBE_INPUT_ACTION_UP, VIBE_INPUT_ACTION_DOWN, VIBE_INPUT_VOICE } vibe_input_action_t;
// BSP key order UP=0, DOWN=1, OK=2; event order PRESS=0, CLICK=1, LONG=3.
static inline vibe_input_action_t vibe_input_action(unsigned key, unsigned event) {
    if (key == 2 && event == 0) return VIBE_INPUT_VOICE;
    if (key > 1) return VIBE_INPUT_NONE;
    if (event == 1) return key == 0 ? VIBE_INPUT_PREVIOUS : VIBE_INPUT_NEXT;
    if (event == 3) return key == 0 ? VIBE_INPUT_ACTION_UP : VIBE_INPUT_ACTION_DOWN;
    return VIBE_INPUT_NONE;
}
// Mean absolute PCM amplitude, with a modest noise floor and no float/DSP allocation.
static inline uint8_t vibe_pcm_level(const uint8_t *pcm, size_t bytes) {
    if (!pcm || bytes < 2) return 0;
    uint32_t sum = 0;
    const size_t samples = bytes / 2;
    for (size_t i = 0; i < samples; i++) {
        int32_t v = (int16_t)((uint16_t)pcm[i*2] | ((uint16_t)pcm[i*2+1] << 8));
        sum += (uint32_t)(v < 0 ? -v : v);
    }
    uint32_t mean = sum / samples;
    if (mean <= 64) return 0;
    uint32_t level = (mean - 64) * 100 / 5000;
    return level > 100 ? 100 : (uint8_t)level;
}

// main/vibe_motion.c —— 动效纯计算的实现。全部整数运算，无浮点、无库依赖。
#include "vibe_motion.h"

// 环上 8 个点的单位坐标（以 256 为 1.0），12 点方向为起点，顺时针。
static const int16_t k_cos8[VIBE_MOTION_DOTS] = {0, 181, 256, 181, 0, -181, -256, -181};
static const int16_t k_sin8[VIBE_MOTION_DOTS] = {-256, -181, 0, 181, 256, 181, 0, -181};

uint8_t vibe_motion_spinner_leader(uint32_t tick_ms, uint32_t period_ms)
{
    if (period_ms < VIBE_MOTION_DOTS) return 0;
    return (uint8_t)((tick_ms / (period_ms / VIBE_MOTION_DOTS)) % VIBE_MOTION_DOTS);
}

uint8_t vibe_motion_spinner_brightness(uint32_t tick_ms, uint32_t period_ms, uint8_t index)
{
    const uint8_t leader = vibe_motion_spinner_leader(tick_ms, period_ms);
    // 领头最亮，沿旋转方向逐级衰减；尾端保留一点余晖，看起来是连续旋转而非单点亮。
    const uint8_t distance = (uint8_t)((leader + VIBE_MOTION_DOTS - index) % VIBE_MOTION_DOTS);
    const uint16_t steps[VIBE_MOTION_DOTS] = {255, 190, 130, 80, 45, 24, 14, 10};
    return (uint8_t)steps[distance];
}

int vibe_motion_breathe(uint32_t tick_ms, uint32_t period_ms, int min, int max)
{
    if (period_ms < 2 || max <= min) return min;
    const uint32_t half = period_ms / 2;
    const uint32_t phase = tick_ms % period_ms;
    const uint32_t ramp = phase < half ? phase : (period_ms - phase);
    return min + (int)((uint32_t)(max - min) * ramp / half);
}

int vibe_motion_expand(uint32_t tick_ms, uint32_t period_ms, int min, int max)
{
    if (period_ms == 0 || max <= min) return min;
    const uint32_t phase = tick_ms % period_ms;
    return min + (int)((uint32_t)(max - min) * phase / period_ms);
}

uint8_t vibe_motion_fade(int value, int min, int max)
{
    if (max <= min) return 255;
    int span = max - min;
    int seen = value - min;
    if (seen < 0) seen = 0;
    if (seen > span) seen = span;
    // 内圈浓、外圈淡：线性反过来即可。
    return (uint8_t)(255 - (uint32_t)seen * 255 / (uint32_t)span);
}

int vibe_motion_fill(uint32_t elapsed_ms, uint32_t total_ms)
{
    if (total_ms == 0) return 100;
    if (elapsed_ms >= total_ms) return 100;
    return (int)((uint32_t)elapsed_ms * 100 / total_ms);
}

void vibe_motion_ring_point(int cx, int cy, int radius, uint8_t index, int *x, int *y)
{
    const uint8_t i = index % VIBE_MOTION_DOTS;
    const int half = VIBE_MOTION_DOT_SIZE / 2;
    const int dx = (int)k_cos8[i] * radius / 256;
    const int dy = (int)k_sin8[i] * radius / 256;
    if (x) *x = cx + dx - half;
    if (y) *y = cy + dy - half;
}

int vibe_motion_level_height(int level, int max_height)
{
    if (level < 0) level = 0;
    if (level > 100) level = 100;
    int h = max_height * level / 100;
    if (h < 2) h = 2; // 静音时也要留一小截，避免“没反应”的错觉
    return h;
}

int vibe_motion_wave_height(uint32_t tick_ms, uint8_t index)
{
    // 三格波形依次起伏：相位错开 1/3 周期，静止时（voice 未就绪）由调用方压平。
    const uint32_t period = 900;
    const uint32_t phase = (tick_ms + (uint32_t)index * (period / 3)) % period;
    const int heights[6] = {4, 8, 14, 10, 6, 4};
    return heights[phase / (period / 6)];
}

int vibe_motion_flow_offset(uint32_t tick_ms, uint32_t period_ms, int span)
{
    if (period_ms == 0 || span <= 0) return 0;
    return (int)((tick_ms % period_ms) * (uint32_t)span / period_ms);
}

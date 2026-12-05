// tests/test_vibe_motion.c —— 动效纯计算的主机测试。
#include <assert.h>
#include <stdio.h>
#include "vibe_motion.h"

int main(void)
{
    assert(vibe_motion_spinner_leader(100,1)==0);
    assert(vibe_motion_breathe(100,1,3,7)==3);
    // 旋转：领头点随时间前进，且始终落在 0..7 内。
    assert(vibe_motion_spinner_leader(0, 800) == 0);
    assert(vibe_motion_spinner_leader(100, 800) == 1);
    assert(vibe_motion_spinner_leader(700, 800) == 7);
    assert(vibe_motion_spinner_leader(800, 800) == 0);
    assert(vibe_motion_spinner_leader(999999, 800) < VIBE_MOTION_DOTS);

    // 亮度沿旋转方向单调递减，领头最亮，尾端不为 0（留余晖）。
    const uint8_t leader = vibe_motion_spinner_leader(0, 800);
    assert(vibe_motion_spinner_brightness(0, 800, leader) == 255);
    int previous = 256;
    for (uint8_t step = 0; step < VIBE_MOTION_DOTS; step++) {
        const uint8_t index = (uint8_t)((leader + VIBE_MOTION_DOTS - step) % VIBE_MOTION_DOTS);
        const int value = vibe_motion_spinner_brightness(0, 800, index);
        assert(value < previous);
        previous = value;
    }
    assert(previous > 0);

    // 呼吸：半个周期到顶，一个周期回到起点，且始终在 [min,max] 内。
    assert(vibe_motion_breathe(0, 1000, 10, 20) == 10);
    assert(vibe_motion_breathe(500, 1000, 10, 20) == 20);
    assert(vibe_motion_breathe(1000, 1000, 10, 20) == 10);
    for (uint32_t t = 0; t <= 1000; t += 37) {
        const int v = vibe_motion_breathe(t, 1000, 10, 20);
        assert(v >= 10 && v <= 20);
    }
    assert(vibe_motion_breathe(12345, 0, 10, 20) == 10); // period 为 0 不能除零

    // 扩散与淡出：内圈不透明，外圈趋近透明。
    assert(vibe_motion_expand(0, 800, 20, 60) == 20);
    assert(vibe_motion_expand(799, 800, 20, 60) < 60);
    assert(vibe_motion_fade(20, 20, 60) == 255);
    assert(vibe_motion_fade(60, 20, 60) == 0);
    assert(vibe_motion_fade(40, 20, 60) > 0 && vibe_motion_fade(40, 20, 60) < 255);

    // 填充：单调不减，封顶 100%。
    assert(vibe_motion_fill(0, 500) == 0);
    assert(vibe_motion_fill(250, 500) == 50);
    assert(vibe_motion_fill(500, 500) == 100);
    assert(vibe_motion_fill(9999, 500) == 100);
    assert(vibe_motion_fill(10, 0) == 100);

    // 环上点：8 个点互不重合，且都在半径范围内。
    for (uint8_t i = 0; i < VIBE_MOTION_DOTS; i++) {
        int x = 0, y = 0;
        vibe_motion_ring_point(100, 100, 30, i, &x, &y);
        const int dx = x + VIBE_MOTION_DOT_SIZE / 2 - 100;
        const int dy = y + VIBE_MOTION_DOT_SIZE / 2 - 100;
        const int distance = dx * dx + dy * dy;
        assert(distance > (30 - 4) * (30 - 4) && distance < (30 + 4) * (30 + 4));
    }
    int x = 0, y = 0;
    vibe_motion_ring_point(100, 100, 30, 0, &x, &y);
    assert(x == 100 - VIBE_MOTION_DOT_SIZE / 2 && y == 100 - 30 - VIBE_MOTION_DOT_SIZE / 2);
    vibe_motion_ring_point(100, 100, 30, 4, &x, &y);
    assert(y == 100 + 30 - VIBE_MOTION_DOT_SIZE / 2);

    // 声条：0 电平时仍有最小高度，100 时到顶，越界自动夹紧。
    assert(vibe_motion_level_height(0, 60) >= 2);
    assert(vibe_motion_level_height(100, 60) == 60);
    assert(vibe_motion_level_height(-5, 60) >= 2);
    assert(vibe_motion_level_height(500, 60) == 60);

    // 波形与流动：都在有限范围内循环。
    for (uint32_t t = 0; t < 2000; t += 13) {
        const int h = vibe_motion_wave_height(t, 1);
        assert(h >= 4 && h <= 14);
        const int off = vibe_motion_flow_offset(t, 800, 40);
        assert(off >= 0 && off < 40);
    }
    assert(vibe_motion_flow_offset(0, 800, 40) == 0);
    assert(vibe_motion_flow_offset(12345, 0, 40) == 0);

    printf("vibe_motion: 动效计算 PASS\n");
    printf("  旋转 8 点 / 呼吸 10-20 / 扩散 20-60 / 填充 0-100 / 声条最小 2px\n");
    return 0;
}

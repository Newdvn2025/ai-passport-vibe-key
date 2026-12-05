// main/vibe_motion.h —— UI 动效与布局的纯计算（不依赖 LVGL/ESP-IDF，可在主机测试）。
//
// 屏幕只有 240×320，动画必须靠“少量几何体的相位差”表达，不能靠帧动画资源。
// 这里把所有随时间变化的量收敛成纯函数：给一个毫秒刻度，返回尺寸/亮度/坐标。
// vibe_ui.c 只负责把这些数套到 LVGL 对象上。
#pragma once

#include <stdint.h>

#define VIBE_MOTION_DOTS 8      // 环上参考点数（轨道点用相邻点插值得到平滑运动）
#define VIBE_MOTION_DOT_SIZE 7  // 参考点的边长

// Compatibility helpers retained for existing motion callers and host tests.
uint8_t vibe_motion_spinner_leader(uint32_t tick_ms, uint32_t period_ms);
uint8_t vibe_motion_spinner_brightness(uint32_t tick_ms, uint32_t period_ms, uint8_t index);

// 「工作中」：一个点沿圆周匀速绕行（Apple 活动环式的克制动效）。
// 返回点中心的左上角坐标；半径恒定（整数归一化）。
void vibe_motion_orbit_point(int cx, int cy, int radius, uint32_t tick_ms,
                             uint32_t period_ms, int *x, int *y);

// 呼吸/脉冲：返回 min..max 之间的整数值（三角波，避免 sin 的浮点依赖）。
int vibe_motion_breathe(uint32_t tick_ms, uint32_t period_ms, int min, int max);
// 扩散：从 min 线性长到 max 并循环，用于信号环、完成庆祝。
int vibe_motion_expand(uint32_t tick_ms, uint32_t period_ms, int min, int max);
// 扩散环的透明度：越外圈越淡，返回 0..255。
uint8_t vibe_motion_fade(int value, int min, int max);

// 填充进度 0..100，用于长按反馈条。
int vibe_motion_fill(uint32_t elapsed_ms, uint32_t total_ms);

// 环上第 index 个点的左上角坐标（点为正方形，居中对齐）。
void vibe_motion_ring_point(int cx, int cy, int radius, uint8_t index, int *x, int *y);

// 音量电平 → 声条高度（level 0..100）。
int vibe_motion_level_height(int level, int max_height);

// 三格波形（语音通道图标）：返回第 i 格的高度。
int vibe_motion_wave_height(uint32_t tick_ms, uint8_t index);

// 链路上流动的数据点偏移：0..span-1 循环。
int vibe_motion_flow_offset(uint32_t tick_ms, uint32_t period_ms, int span);

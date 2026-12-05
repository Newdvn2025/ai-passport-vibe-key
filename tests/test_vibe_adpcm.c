// tests/test_vibe_adpcm.c —— IMA ADPCM 主机测试（不依赖 ESP-IDF）。
// 校验：码率/帧长契约、静音与直流的收敛、斜坡往返误差、以及与 Mac 端共用的
// 黄金向量（测试会打印出来，用于生成 Swift 侧的对照常量）。
#include "vibe_adpcm.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void check(int ok, const char *what) {
    if (!ok) {
        failures++;
        fprintf(stderr, "FAIL: %s\n", what);
    }
}

static void test_frame_contract(void) {
    check(VIBE_ADPCM_FRAME_SAMPLES == 320, "20ms @16kHz 应为 320 样本");
    check(VIBE_ADPCM_FRAME_BYTES == 160, "4-bit 下 320 样本应为 160 字节");
}

static void test_silence_is_all_zero(void) {
    int16_t in[VIBE_ADPCM_FRAME_SAMPLES] = {0};
    uint8_t out[VIBE_ADPCM_FRAME_BYTES];
    vibe_adpcm_state_t st;
    vibe_adpcm_reset(&st);
    vibe_adpcm_encode(in, VIBE_ADPCM_FRAME_SAMPLES, &st, out);
    int zero = 1;
    for (int i = 0; i < VIBE_ADPCM_FRAME_BYTES; i++) if (out[i] != 0) zero = 0;
    check(zero, "静音应编码为全 0 字节");
    int16_t back[VIBE_ADPCM_FRAME_SAMPLES];
    vibe_adpcm_state_t dec;
    vibe_adpcm_reset(&dec);
    vibe_adpcm_decode(out, VIBE_ADPCM_FRAME_BYTES, &dec, back);
    int silent = 1;
    for (int i = 0; i < VIBE_ADPCM_FRAME_SAMPLES; i++) if (back[i] != 0) silent = 0;
    check(silent, "全 0 字节应解码回静音");
}

static void test_dc_converges(void) {
    int16_t in[VIBE_ADPCM_FRAME_SAMPLES];
    for (int i = 0; i < VIBE_ADPCM_FRAME_SAMPLES; i++) in[i] = 8000;
    uint8_t out[VIBE_ADPCM_FRAME_BYTES];
    int16_t back[VIBE_ADPCM_FRAME_SAMPLES];
    vibe_adpcm_state_t enc, dec;
    vibe_adpcm_reset(&enc); vibe_adpcm_reset(&dec);
    vibe_adpcm_encode(in, VIBE_ADPCM_FRAME_SAMPLES, &enc, out);
    vibe_adpcm_decode(out, VIBE_ADPCM_FRAME_BYTES, &dec, back);
    int worst = 0;
    for (int i = VIBE_ADPCM_FRAME_SAMPLES - 32; i < VIBE_ADPCM_FRAME_SAMPLES; i++) {
        int d = back[i] - 8000;
        if (d < 0) d = -d;
        if (d > worst) worst = d;
    }
    check(worst <= 64, "直流在收敛后误差应小于 64");
    check(abs(back[0] - 8000) > 64, "首样本允许较大追赶误差");
}

// 会话开头步长表还在爬升，前若干样本误差必然偏大；质量断言只看稳态。
#define SETTLE 32
static void steady_error(const int16_t *in, const int16_t *back, int n,
                         int *worst_out, double *ratio_out) {
    int worst = 0;
    double energy = 0, error = 0;
    for (int i = SETTLE; i < n; i++) {
        int d = back[i] - in[i];
        if (d < 0) d = -d;
        if (d > worst) worst = d;
        energy += (double)in[i] * in[i];
        error += (double)d * d;
    }
    *worst_out = worst;
    *ratio_out = energy > 0 ? error / energy : 0;
}

static void test_ramp_roundtrip(void) {
    int16_t in[VIBE_ADPCM_FRAME_SAMPLES];
    for (int i = 0; i < VIBE_ADPCM_FRAME_SAMPLES; i++) in[i] = (int16_t)(-32000 + i * 200);
    uint8_t out[VIBE_ADPCM_FRAME_BYTES + 8];
    memset(out, 0xAA, sizeof(out));
    int16_t back[VIBE_ADPCM_FRAME_SAMPLES];
    vibe_adpcm_state_t enc, dec;
    vibe_adpcm_reset(&enc); vibe_adpcm_reset(&dec);
    vibe_adpcm_encode(in, VIBE_ADPCM_FRAME_SAMPLES, &enc, out);
    vibe_adpcm_decode(out, VIBE_ADPCM_FRAME_BYTES, &dec, back);
    for (int i = VIBE_ADPCM_FRAME_BYTES; i < (int)sizeof(out); i++) {
        check(out[i] == 0xAA, "编码不得越界写入");
    }
    int worst; double ratio;
    steady_error(in, back, VIBE_ADPCM_FRAME_SAMPLES, &worst, &ratio);
    check(worst <= 4096, "斜坡稳态最大误差应在 4096 以内");
    check(ratio < 0.02, "斜坡稳态误差能量应小于信号的 2%");
}

static void test_streaming_state_continuity(void) {
    // 连续两包：状态必须跨包延续，否则每包开头都会出现爆音。
    int16_t in[VIBE_ADPCM_FRAME_SAMPLES * 2];
    for (int i = 0; i < VIBE_ADPCM_FRAME_SAMPLES * 2; i++) {
        in[i] = (int16_t)(12000 * sin(2 * 3.14159265358979 * 440 * i / 16000.0));
    }
    uint8_t out[VIBE_ADPCM_FRAME_BYTES * 2];
    int16_t back[VIBE_ADPCM_FRAME_SAMPLES * 2];
    vibe_adpcm_state_t enc, dec;
    vibe_adpcm_reset(&enc); vibe_adpcm_reset(&dec);
    vibe_adpcm_encode(in, VIBE_ADPCM_FRAME_SAMPLES, &enc, out);
    vibe_adpcm_encode(in + VIBE_ADPCM_FRAME_SAMPLES, VIBE_ADPCM_FRAME_SAMPLES, &enc, out + VIBE_ADPCM_FRAME_BYTES);
    vibe_adpcm_decode(out, VIBE_ADPCM_FRAME_BYTES, &dec, back);
    vibe_adpcm_decode(out + VIBE_ADPCM_FRAME_BYTES, VIBE_ADPCM_FRAME_BYTES, &dec, back + VIBE_ADPCM_FRAME_SAMPLES);
    int worst; double ratio;
    steady_error(in, back, VIBE_ADPCM_FRAME_SAMPLES * 2, &worst, &ratio);
    check(worst <= 2048, "440Hz 正弦稳态最大误差应在 2048 以内");
    check(ratio < 0.02, "正弦稳态误差能量应小于信号的 2%");
    // 第二包开头不应出现新的收敛台阶：证明状态跨包延续。
    int seam = 0;
    for (int i = VIBE_ADPCM_FRAME_SAMPLES; i < VIBE_ADPCM_FRAME_SAMPLES + 8; i++) {
        int d = back[i] - in[i];
        if (d < 0) d = -d;
        if (d > seam) seam = d;
    }
    check(seam <= 2048, "跨包接缝处不应出现新的收敛台阶");
}

static void print_golden(void) {
    // 与 Mac 端 ADPCM.swift 共用的黄金向量：斜坡输入的前 16 字节与状态。
    int16_t in[16];
    for (int i = 0; i < 16; i++) in[i] = (int16_t)(-32000 + i * 200);
    uint8_t out[8];
    vibe_adpcm_state_t st;
    vibe_adpcm_reset(&st);
    vibe_adpcm_encode(in, 16, &st, out);
    printf("golden bytes:");
    for (int i = 0; i < 8; i++) printf(" 0x%02X,", out[i]);
    printf("\ngolden state: predictor=%d index=%u\n", st.predictor, st.index);
}

int main(void) {
    test_frame_contract();
    test_silence_is_all_zero();
    test_dc_converges();
    test_ramp_roundtrip();
    test_streaming_state_continuity();
    print_golden();
    if (failures) {
        fprintf(stderr, "%d 项失败\n", failures);
        return 1;
    }
    printf("vibe_adpcm: OK\n");
    return 0;
}

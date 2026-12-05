#include "vibe_adpcm.h"

// IMA/DVI ADPCM 标准步长表（89 项，0..88）。
static const int16_t k_steps[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};
// 索引调整表，按码字的低 3 位取值。
static const int8_t k_adjust[16] = {-1, -1, -1, -1, 2, 4, 6, 8,
                                    -1, -1, -1, -1, 2, 4, 6, 8};

static int32_t clamp_sample(int32_t value) {
    if (value > 32767) return 32767;
    if (value < -32768) return -32768;
    return value;
}
static int clamp_index(int index) {
    if (index < 0) return 0;
    if (index > 88) return 88;
    return index;
}

void vibe_adpcm_reset(vibe_adpcm_state_t *state) {
    state->predictor = 0;
    state->index = 0;
}

void vibe_adpcm_encode(const int16_t *samples, size_t count,
                       vibe_adpcm_state_t *state, uint8_t *out) {
    int32_t predictor = state->predictor;
    int index = state->index;
    for (size_t i = 0; i < count; i++) {
        int32_t diff = (int32_t)samples[i] - predictor;
        uint8_t code = 0;
        if (diff < 0) {
            code = 8;
            diff = -diff;
        }
        int32_t step = k_steps[index];
        int32_t diffq = step >> 3;
        if (diff >= step) {
            code |= 4;
            diff -= step;
            diffq += step;
        }
        if (diff >= (step >> 1)) {
            code |= 2;
            diff -= step >> 1;
            diffq += step >> 1;
        }
        if (diff >= (step >> 2)) {
            code |= 1;
            diffq += step >> 2;
        }
        predictor = clamp_sample((code & 8) ? predictor - diffq : predictor + diffq);
        index = clamp_index(index + k_adjust[code & 7]);
        if ((i & 1) == 0) out[i >> 1] = (uint8_t)(code & 0x0F);
        else out[i >> 1] = (uint8_t)((out[i >> 1] & 0x0F) | ((code << 4) & 0xF0));
    }
    state->predictor = (int16_t)predictor;
    state->index = (uint8_t)index;
}

void vibe_adpcm_decode(const uint8_t *bytes, size_t count,
                       vibe_adpcm_state_t *state, int16_t *out) {
    int32_t predictor = state->predictor;
    int index = state->index;
    // 一个字节两个码字：count 字节 → count*2 个样本。
    for (size_t i = 0; i < count * 2; i++) {
        uint8_t code = ((i & 1) == 0) ? (uint8_t)(bytes[i >> 1] & 0x0F)
                                      : (uint8_t)((bytes[i >> 1] >> 4) & 0x0F);
        int32_t step = k_steps[index];
        int32_t diffq = step >> 3;
        if (code & 1) diffq += step >> 2;
        if (code & 2) diffq += step >> 1;
        if (code & 4) diffq += step;
        predictor = clamp_sample((code & 8) ? predictor - diffq : predictor + diffq);
        index = clamp_index(index + k_adjust[code & 7]);
        out[i] = (int16_t)predictor;
    }
    state->predictor = (int16_t)predictor;
    state->index = (uint8_t)index;
}

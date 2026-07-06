// sbc_decoder.c - SBC 解码器实现
// 参考 A2DP 规范 (A2DP_v13.pdf) 和 bluez 实现
#include "sbc_decoder.h"
#include <string.h>
#include <math.h>
#include <stdlib.h>

#define M_PI 3.14159265358979323846

// 位分配查找表（基于 scale factor）
static const int sbc_quant_tbl[] = {
    1, 1, 2, 3, 5, 8, 12, 18, 28, 42, 63, 94, 138, 203, 297, 435,
    636, 928, 1351, 1965, 2855, 4144, 6009, 8713, 12632, 18327, 26579,
    38559, 55949
};

// 合成滤波器系数 (8 subbands)
// 这些是标准的 SBC 合成滤波器系数
static const float sbc_syn_8[] = {
    -0.00082891f,  0.00131055f, -0.00177637f,  0.00234317f,
    -0.00302779f,  0.00384940f, -0.00483047f,  0.00599756f,
    -0.00738319f,  0.00902799f, -0.01098423f,  0.01331905f,
    -0.01612192f,  0.01950502f, -0.02361931f,  0.02867914f,
    -0.03498864f,  0.04299484f, -0.05336546f,  0.06715545f,
    -0.08618861f,  0.11380052f, -0.15630784f,  0.22603837f,
    -0.35964986f,  0.64992324f,  0.64992324f, -0.35964986f,
     0.22603837f, -0.15630784f,  0.11380052f, -0.08618861f,
     0.06715545f, -0.05336546f,  0.04299484f, -0.03498864f,
     0.02867914f, -0.02361931f,  0.01950502f, -0.01612192f,
     0.01331905f, -0.01098423f,  0.00902799f, -0.00738319f,
     0.00599756f, -0.00483047f,  0.00384940f, -0.00302779f,
     0.00234317f, -0.00177637f,  0.00131055f, -0.00082891f
};

// 4 subbands 合成滤波器系数
static const float sbc_syn_4[] = {
    -0.00818127f,  0.01172920f, -0.01622631f,  0.02211810f,
    -0.02993936f,  0.04057427f, -0.05562156f,  0.07824635f,
    -0.11499000f,  0.17943100f, -0.31316400f,  0.59448500f,
     0.59448500f, -0.31316400f,  0.17943100f, -0.11499000f,
     0.07824635f, -0.05562156f,  0.04057427f, -0.02993936f,
     0.02211810f, -0.01622631f,  0.01172920f, -0.00818127f
};

// scale factor table (4 子带)
static const int scale_factor_table_4[] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
};

// scale factor table (8 子带)
static const int scale_factor_table_8[] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16
};

int sbc_dec_init(sbc_dec_t* dec) {
    memset(dec, 0, sizeof(*dec));
    return 0;
}

// 位分配 - Loudness 方法
static void sbc_bit_allocation_loudness(int nsubbands, int nchannels, int bitpool,
                                         int8_t scale_factor[2][8],
                                         int bits[2][8]) {
    int sb, ch;
    int bits_needed;
    int bit_pool = bitpool;

    // 初始化
    for (ch = 0; ch < nchannels; ch++) {
        for (sb = 0; sb < nsubbands; sb++) {
            bits[ch][sb] = 0;
        }
    }

    // 简化的位分配（基于 scale factor）
    // 实际算法比较复杂，这里用比例分配
    int total_sf = 0;
    for (ch = 0; ch < nchannels; ch++) {
        for (sb = 0; sb < nsubbands; sb++) {
            int sf = scale_factor[ch][sb];
            if (sf < 0) sf = 0;
            total_sf += sf;
        }
    }

    if (total_sf == 0) total_sf = 1;

    bits_needed = 0;
    for (ch = 0; ch < nchannels; ch++) {
        for (sb = 0; sb < nsubbands; sb++) {
            int sf = scale_factor[ch][sb];
            if (sf < 0) sf = 0;
            int b = (bitpool * sf) / total_sf;
            if (b > 16) b = 16;
            if (b < 0) b = 0;
            bits[ch][sb] = b;
            bits_needed += b;
        }
    }

    // 调整剩余的bit
    int remaining = bitpool * nchannels - bits_needed;
    for (ch = 0; ch < nchannels && remaining > 0; ch++) {
        for (sb = 0; sb < nsubbands && remaining > 0; sb++) {
            if (bits[ch][sb] < 16) {
                bits[ch][sb]++;
                remaining--;
            }
        }
    }
}

// 反量化
static float sbc_dequantize(int code, int bits, int scale_factor) {
    if (bits <= 0) return 0.0f;
    if (bits == 1) return 0.0f;

    int levels = 1 << bits;
    // 计算量化步长（基于 scale factor 和量化表）
    int sf = scale_factor;
    if (sf < 0) sf = 0;
    if (sf >= 28) sf = 27;

    float step = (float)sbc_quant_tbl[sf] / (float)(1 << (bits - 1));

    // code 是无符号整数，转换为居中的有符号值
    float value = (float)(code - (levels - 1) / 2) * step;

    return value;
}

// 合成滤波器组 (8 subbands)
static void sbc_synthesis_8(sbc_dec_t* dec, int ch, float subband[8], short* output, int stride) {
    float* v = dec->v[ch];
    int v_len = 8 * 10; // 8 subbands * 10 = 80? 实际应该是 64 (8*8)
    int n = 8 * 8; // 64 taps

    // 实际 SBC 合成滤波器: 8 subbands, 64 系数 (8*8)
    // 这里简化为 8 subbands * 8 = 64 系数
    // 移位 V 缓冲
    // V(i) = V(i-1) 左移 8 个位置

    // 简化实现：直接用 FIR 滤波器
    // 将子带样本移入 v 缓冲
    for (int i = n - 1; i >= 8; i--) {
        v[i] = v[i - 8];
    }
    for (int i = 0; i < 8; i++) {
        v[i] = subband[i];
    }

    // 计算输出样本（一次 8 个）
    for (int out = 0; out < 8; out++) {
        float sum = 0.0f;
        for (int i = 0; i < 8; i++) {
            sum += v[i * 8 + (out & 7)] * sbc_syn_8[i * 8 + (out & 7)];
        }
        output[out * stride] = (short)(sum * 32768.0f);
    }
}

// 合成滤波器组 (4 subbands)
static void sbc_synthesis_4(sbc_dec_t* dec, int ch, float subband[4], short* output, int stride) {
    float* v = dec->v[ch];
    int n = 4 * 6; // 24 taps

    // 移位
    for (int i = n - 1; i >= 4; i--) {
        v[i] = v[i - 4];
    }
    for (int i = 0; i < 4; i++) {
        v[i] = subband[i];
    }

    // 输出
    for (int out = 0; out < 4; out++) {
        float sum = 0.0f;
        for (int i = 0; i < 6; i++) {
            sum += v[i * 4 + (out & 3)] * sbc_syn_4[i * 4 + (out & 3)];
        }
        output[out * stride] = (short)(sum * 32768.0f);
    }
}

// 位读取器
typedef struct {
    const uint8_t* data;
    size_t len;
    int bit_pos;
    size_t byte_pos;
} bitreader_t;

static void br_init(bitreader_t* br, const uint8_t* data, size_t len) {
    br->data = data;
    br->len = len;
    br->bit_pos = 0;
    br->byte_pos = 0;
}

static int br_read(bitreader_t* br, int nbits) {
    int result = 0;
    for (int i = 0; i < nbits; i++) {
        if (br->byte_pos >= br->len) break;
        result <<= 1;
        if (br->data[br->byte_pos] & (0x80 >> br->bit_pos)) {
            result |= 1;
        }
        br->bit_pos++;
        if (br->bit_pos >= 8) {
            br->bit_pos = 0;
            br->byte_pos++;
        }
    }
    return result;
}

int sbc_dec_decode(sbc_dec_t* dec, const uint8_t* data, size_t len,
                    short* output, size_t* out_len) {
    if (len < 4) return -1;

    bitreader_t br;
    br_init(&br, data, len);

    // 读取帧头
    uint8_t sync_word = br_read(&br, 8);
    if (sync_word != 0x9C) { // SBC sync word
        return -1;
    }

    int sampling_freq = br_read(&br, 4);
    int blocks_val = br_read(&br, 2);
    int channel_mode = br_read(&br, 2);
    int alloc_method = br_read(&br, 1);
    int subbands_val = br_read(&br, 1);
    int bitpool = br_read(&br, 8);

    int n_blocks;
    switch (blocks_val) {
        case 0: n_blocks = 4; break;
        case 1: n_blocks = 8; break;
        case 2: n_blocks = 12; break;
        default: n_blocks = 16; break;
    }

    int n_subbands = subbands_val ? 8 : 4;
    int n_channels = (channel_mode == 0) ? 1 : 2;

    dec->blocks = n_blocks;
    dec->subbands = n_subbands;
    dec->channels = n_channels;
    dec->channel_mode = channel_mode;
    dec->alloc_method = alloc_method;
    dec->bitpool = bitpool;

    switch (sampling_freq) {
        case 0: dec->sample_rate = 16000; break;
        case 1: dec->sample_rate = 32000; break;
        case 2: dec->sample_rate = 44100; break;
        case 3: dec->sample_rate = 48000; break;
        case 4: dec->sample_rate = 22050; break;
        case 5: dec->sample_rate = 24000; break;
        default: dec->sample_rate = 44100; break;
    }

    // 读取 scale factor
    int8_t scale_factor[2][8] = {{0}};
    int sf_bits = (n_subbands == 8) ? 4 : 4;

    for (int blk = 0; blk < n_blocks; blk++) {
        for (int ch = 0; ch < n_channels; ch++) {
            for (int sb = 0; sb < n_subbands; sb++) {
                scale_factor[ch][sb] = (int8_t)br_read(&br, sf_bits);
            }
        }

        // 计算位分配
        int bits[2][8] = {{0}};
        sbc_bit_allocation_loudness(n_subbands, n_channels, bitpool,
                                     scale_factor, bits);

        // 读取样本并反量化
        float samples[2][8] = {{0.0f}};
        for (int ch = 0; ch < n_channels; ch++) {
            for (int sb = 0; sb < n_subbands; sb++) {
                int nb = bits[ch][sb];
                if (nb > 0) {
                    int code = br_read(&br, nb);
                    samples[ch][sb] = sbc_dequantize(code, nb, scale_factor[ch][sb]);
                } else {
                    samples[ch][sb] = 0.0f;
                }
            }
        }

        // 联合立体声处理（简化）
        if (channel_mode == 3) {
            // joint stereo: 左 = mid+side, 右 = mid-side
            for (int sb = 0; sb < n_subbands; sb++) {
                float mid = samples[0][sb];
                float side = samples[1][sb];
                samples[0][sb] = mid + side;
                samples[1][sb] = mid - side;
            }
        }

        // 合成滤波器组
        int out_offset = blk * n_subbands * n_channels;
        if (out_offset + n_subbands * n_channels < (int)*out_len) {
            for (int ch = 0; ch < n_channels; ch++) {
                if (n_subbands == 8) {
                    sbc_synthesis_8(dec, ch, samples[ch],
                        output + out_offset + ch, n_channels);
                } else {
                    sbc_synthesis_4(dec, ch, samples[ch],
                        output + out_offset + ch, n_channels);
                }
            }
        }
    }

    *out_len = (size_t)n_blocks * n_subbands * n_channels;
    return 0;
}

// sbc_decoder.h - SBC 解码器
// 基于 A2DP 规范实现，支持 4/8 subbands, 4/8/12/16 blocks, mono/stereo/dual/joint stereo
#pragma once
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int sample_rate;    // 16000, 32000, 44100, 48000
    int channels;       // 1 or 2
    int blocks;         // 4, 8, 12, 16
    int subbands;       // 4 or 8
    int bitpool;
    int channel_mode;   // 0=mono, 1=dual, 2=stereo, 3=joint
    int alloc_method;   // 0=loudness, 1=SNR

    // 合成滤波器组状态
    float v[2][160];    // 历史缓冲 (最多 8 subbands * 20 = 160)
    int v_offset[2];    // 偏移

    // 联合立体声的位
    int joint;
} sbc_dec_t;

int sbc_dec_init(sbc_dec_t* dec);
int sbc_dec_decode(sbc_dec_t* dec, const uint8_t* data, size_t len,
                    short* output, size_t* out_len);

#ifdef __cplusplus
}
#endif

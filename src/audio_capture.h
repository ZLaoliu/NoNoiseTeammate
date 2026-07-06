#pragma once
// audio_capture.h - WASAPI 音频捕获
// 功能：从指定的音频捕获设备（如蓝牙A2DP Sink）捕获PCM数据
#include "app.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <string>
#include <thread>
#include <mutex>
#include <atomic>
#include <vector>
#include <functional>

namespace audio {

using CaptureCallback = std::function<void(const short* pcm, int frames, int sampleRate, int channels)>;

struct AudioCaptureDevice {
    std::wstring id;          // WASAPI 设备 ID (端点 ID)
    std::wstring name;        // 设备名称
    std::wstring interfacePath; // 设备接口路径 (用于 SetupDi)
    std::wstring btAddr;      // 蓝牙地址 (如果是蓝牙设备)
};

class AudioCapture {
public:
    AudioCapture();
    ~AudioCapture();

    // 枚举所有音频捕获设备
    static std::vector<AudioCaptureDevice> EnumerateDevices();

    // 枚举蓝牙 A2DP Sink 设备
    static std::vector<AudioCaptureDevice> EnumerateBtDevices();

    // 开始捕获
    bool Start(const std::wstring& deviceId, CaptureCallback callback);

    // 停止捕获
    void Stop();

    bool IsCapturing() const { return capturing_; }

private:
    void CaptureThread();
    bool OpenDevice(const std::wstring& deviceId);
    void CloseDevice();

    std::thread captureTh_;
    std::atomic<bool> running_{false};
    std::atomic<bool> capturing_{false};

    CaptureCallback callback_;
    std::wstring deviceId_;

    IAudioClient* audioClient_ = nullptr;
    IAudioCaptureClient* captureClient_ = nullptr;
    UINT32 bufferFrames_ = 0;
    HANDLE event_ = nullptr;

    WAVEFORMATEX* mixFormat_ = nullptr;
};

} // namespace audio

#pragma once
// audio.h - 音频播放管理
// 功能：接收 A2DP 解码后的 PCM 数据，用 WASAPI 播放
#include "app.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <string>
#include <thread>
#include <mutex>
#include <atomic>
#include <vector>

namespace audio {

class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();

    bool Init();
    void Start();
    void Stop();

    bool IsPlaying() const { return playing_; }
    bool SetVolume(float v);
    float GetVolume() { return volume_; }

    // 喂入 PCM 数据（16-bit 有符号）
    void FeedPcm(const short* pcm, int frames, int sampleRate, int channels);

private:
    void RenderThread();
    bool OpenDevice(int sampleRate, int channels);
    void CloseDevice();

    std::thread renderTh_;
    std::atomic<bool> running_{false};
    std::atomic<bool> playing_{false};

    std::mutex mtx_;
    std::vector<short> buffer_;
    size_t bufWritePos_ = 0;
    size_t bufReadPos_ = 0;

    float volume_ = 1.0f;
    int sampleRate_ = 44100;
    int channels_ = 2;

    IAudioClient* audioClient_ = nullptr;
    IAudioRenderClient* renderClient_ = nullptr;
    UINT32 bufferFrames_ = 0;
    HANDLE event_ = nullptr;
};

// 蓝牙 A2DP 设备音量控制
// 通过 WASAPI IAudioEndpointVolume 控制蓝牙音频渲染端点的主音量
class BtVolumeControl {
public:
    BtVolumeControl();
    ~BtVolumeControl();

    // 根据蓝牙设备名称/地址查找并绑定到对应的音频渲染端点
    bool BindToDevice(const std::wstring& deviceName, const std::wstring& btAddr);

    // 设置音量 (0.0 - 1.0)
    bool SetVolume(float v);

    // 获取当前音量
    float GetVolume();

    // 是否已绑定
    bool IsBound() const { return endpointVolume_ != nullptr || sessionVolume_ != nullptr; }

    // 重新绑定（设备可能变化）
    void Rebind();

    // 释放资源
    void Release();

    // 调试：列出所有音频渲染设备
    static void ListAllRenderDevices();

    // 调试：列出所有音频会话
    static void ListAllSessions();

private:
    bool FindEndpoint(const std::wstring& deviceName, const std::wstring& btAddr);
    bool FindSession();

    IMMDeviceEnumerator* enumerator_ = nullptr;
    IAudioEndpointVolume* endpointVolume_ = nullptr;
    ISimpleAudioVolume* sessionVolume_ = nullptr;
    std::wstring lastDeviceName_;
    std::wstring lastBtAddr_;
};

// 音频设备信息
struct AudioDeviceInfo {
    std::wstring id;
    std::wstring name;
    bool isDefault = false;
};

// 枚举所有活跃的音频渲染设备
std::vector<AudioDeviceInfo> EnumRenderDevices();

// 切换默认音频输出设备
bool SetDefaultRenderDevice(const std::wstring& deviceId);

} // namespace audio

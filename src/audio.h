#pragma once
// audio.h - WASAPI 独立音量控制（手机 A2DP 音频流）
// 枚举所有渲染端点，定位蓝牙 A2DP 流并独立调节音量
#include "app.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <atomic>
#include <thread>
#include <mutex>
#include <string>
#include <vector>

namespace audio {

// 音频会话管理器
class AudioSessionManager {
public:
    AudioSessionManager();
    ~AudioSessionManager();

    AudioSessionManager(const AudioSessionManager&) = delete;
    AudioSessionManager& operator=(const AudioSessionManager&) = delete;

    bool Init();
    bool Start(HWND notifyWnd);
    void Stop();

    bool SetVolume(float v);
    float GetVolume();
    bool HasStream() const { return hasStream_; }
    std::wstring GetEndpointName();

private:
    void WatchThread(HWND wnd);
    bool FindA2dpStream();  // 查找 A2DP 音频流
    void ReleaseStream();

    std::thread th_;
    std::atomic<bool> running_{false};
    std::atomic<bool> hasStream_{false};
    std::mutex mtx_;
    float volume_ = 1.0f;
    HWND notifyWnd_ = nullptr;

    // 当前绑定的会话
    ISimpleAudioVolume* simpleVol_ = nullptr;
    IAudioSessionControl2* session_ = nullptr;
    std::wstring currentEndpointId_;
    std::wstring currentEndpointName_;

    // 端点计数（用于检测变化）
    int lastEndpointCount_ = -1;
};

} // namespace audio

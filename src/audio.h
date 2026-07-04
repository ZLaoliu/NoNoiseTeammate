#pragma once
// audio.h - WASAPI 独立音量控制（手机 A2DP 音频流）
// 通过 WASAPI 的 IAudioStreamVolume / IChannelAudioVolume
// 在捕获或渲染会话上独立调节音量，不影响系统主音量
#include "app.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <atomic>
#include <thread>
#include <mutex>

namespace audio {

// 音频会话管理器：负责定位蓝牙 A2DP 渲染端点并独立调节其音量
class AudioSessionManager {
public:
    AudioSessionManager();
    ~AudioSessionManager();

    AudioSessionManager(const AudioSessionManager&) = delete;
    AudioSessionManager& operator=(const AudioSessionManager&) = delete;

    // 初始化 COM
    bool Init();

    // 启动监听：枚举所有渲染会话，找到蓝牙 A2DP 流
    bool Start(HWND notifyWnd);

    // 停止监听
    void Stop();

    // 设置当前 A2DP 流的音量（0.0 - 1.0）
    // 独立于系统主音量
    bool SetVolume(float v);

    // 获取当前 A2DP 流音量
    float GetVolume();

    // 是否找到 A2DP 音频流
    bool HasStream() const { return hasStream_; }

private:
    void WatchThread(HWND wnd);
    bool RefreshSession();

    std::thread th_;
    std::atomic<bool> running_{false};
    std::atomic<bool> hasStream_{false};
    std::mutex mtx_;
    float volume_ = 1.0f;

    // COM 接口（在监听线程中使用）
    IAudioSessionManager2* sessionMgr_ = nullptr;
    IAudioSessionEnumerator* sessionEnum_ = nullptr;
    IAudioSessionControl2* a2dpSession_ = nullptr;
    ISimpleAudioVolume* simpleVol_ = nullptr;
};

} // namespace audio

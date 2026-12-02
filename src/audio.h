#pragma once
// audio.h - 手机蓝牙音频独立音量与静音控制（WASAPI 会话级）
#include "app.h"
#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <functional>

namespace audio {

class BtVolumeControl {
public:
    BtVolumeControl();
    ~BtVolumeControl();

    BtVolumeControl(const BtVolumeControl&) = delete;
    BtVolumeControl& operator=(const BtVolumeControl&) = delete;

    // 启动会话监听并持续同步目标音量/静音状态
    void Start(const std::wstring& deviceName, const std::wstring& btAddr,
               float initialVolume, bool initialMuted);

    // 停止后台监听并释放 COM 资源
    void Stop();

    // 线程安全设置目标音量 [0.0, 1.0] 与静音（立即唤醒后台线程应用）
    void SetVolume(float v);
    void SetMuted(bool muted);

    float GetVolume() const { return targetVolume_.load(); }
    bool IsMuted() const { return targetMuted_.load(); }
    bool IsSessionBound() const { return sessionBound_.load(); }

    // 音频状态回调（线程安全注册/清除）
    using StatusCallback = std::function<void(app::AudioState state, bool bound, float peak)>;
    void SetStatusCallback(StatusCallback cb);

private:
    void WorkerThread(std::wstring deviceName, std::wstring btAddr);
    void NotifyStatus(app::AudioState st, bool bound, float peak);

    std::atomic<bool> running_{false};
    std::atomic<float> targetVolume_{1.0f};
    std::atomic<bool> targetMuted_{false};
    std::atomic<bool> dirty_{true};
    std::atomic<bool> sessionBound_{false};

    HANDLE wakeEvent_ = nullptr;
    std::thread workerTh_;
    std::mutex cbMtx_;
    StatusCallback statusCb_;
};

} // namespace audio

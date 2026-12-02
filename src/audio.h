#pragma once
// audio.h - 蓝牙 A2DP 直采转发引擎（WASAPI Capture -> Render + 独立音量控制）
#include "app.h"
#include <string>
#include <vector>
#include <thread>
#include <atomic>
#include <mutex>
#include <functional>

namespace audio {

struct RenderDevice {
    std::wstring id;    // 空字符串表示跟随 Windows 默认多媒体输出设备
    std::wstring name;  // 界面显示名称
};

class BtVolumeControl {
public:
    BtVolumeControl();
    ~BtVolumeControl();

    BtVolumeControl(const BtVolumeControl&) = delete;
    BtVolumeControl& operator=(const BtVolumeControl&) = delete;

    // 枚举当前活动的音频输出设备（索引0固定为“跟随系统默认输出”）
    static std::vector<RenderDevice> EnumerateRenderDevices();

    // 启动 A2DP 直采转发与独立音量控制（支持空 targetRenderId = 跟随系统默认输出）
    void Start(const std::wstring& deviceName, const std::wstring& btAddr,
               const std::wstring& targetRenderId,
               float initialVolume, bool initialMuted);

    // 运行中热切换目标输出设备（不会断开蓝牙连接）
    void SetTargetRenderDevice(const std::wstring& targetRenderId);

    // 停止后台音频转发并释放所有 WASAPI / COM 资源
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
    std::atomic<bool> renderDirty_{false};
    std::atomic<bool> sessionBound_{false};

    std::mutex targetMtx_;
    std::wstring targetRenderId_;

    HANDLE wakeEvent_ = nullptr;
    std::thread workerTh_;
    std::mutex cbMtx_;
    StatusCallback statusCb_;
};

} // namespace audio

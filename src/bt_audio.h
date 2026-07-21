#pragma once
// bt_audio.h - 蓝牙音频连接（WinRT AudioPlaybackConnection）
// 负责把手机(A2DP 音源)的音频接收到本机播放。
#include "app.h"
#include <string>
#include <vector>
#include <thread>
#include <atomic>
#include <functional>

namespace bt_audio {

struct BtAudioDevice {
    std::wstring id;       // 设备 ID（用于 TryCreateFromId）
    std::wstring name;     // 设备名称
    std::wstring btAddr;   // 蓝牙地址
};

class BtAudioConnection {
public:
    BtAudioConnection();
    ~BtAudioConnection();

    bool Init();

    // 枚举可用的蓝牙音频设备（可被音频接收的远端设备，如手机）
    std::vector<BtAudioDevice> EnumerateDevices();

    // 连接到指定设备（异步：启动后台线程建立 A2DP 接收连接）
    bool Connect(const std::wstring& deviceId);

    void Disconnect();
    bool IsConnected() const { return connected_; }

    // 设置连接完成回调（成功或失败，参数为是否成功）。
    // 回调在连接线程中调用，UI 层应仅用于 PostMessage，不要直接操作控件。
    void SetConnectCallback(std::function<void(bool ok)> cb) { connectCb_ = std::move(cb); }

private:
    void ConnectThread(const std::wstring& deviceId);

    bool inited_ = false;
    std::atomic<bool> connected_{false};
    std::atomic<bool> shouldStop_{false};
    std::thread connectTh_;
    std::function<void(bool ok)> connectCb_;
};

} // namespace bt_audio

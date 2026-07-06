#pragma once
// bt_audio.h - 蓝牙音频连接（WinRT AudioPlaybackConnection）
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

    // 枚举可用的蓝牙音频设备
    std::vector<BtAudioDevice> EnumerateDevices();

    // 连接到指定设备（异步，实际是启动A2DP Sink，等待手机连接）
    bool Connect(const std::wstring& deviceId);

    void Disconnect();
    bool IsConnected() const { return connected_; }

private:
    void ConnectThread(const std::wstring& deviceId);

    bool inited_ = false;
    std::atomic<bool> connected_{false};
    std::atomic<bool> shouldStop_{false};
    std::thread connectTh_;
    void* connection_ = nullptr;
    static bool preheated_;
};

} // namespace bt_audio

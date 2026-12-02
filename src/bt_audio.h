#pragma once
// bt_audio.h - 蓝牙音频接收端连接层（WinRT AudioPlaybackConnection）
#include "app.h"
#include <string>
#include <vector>
#include <thread>
#include <atomic>
#include <mutex>
#include <functional>
#include <cstdint>

namespace bt_audio {

struct BtAudioDevice {
    std::wstring id;                 // 设备接口路径（用于 TryCreateFromId）
    std::wstring name;               // 设备显示名称
    std::wstring btAddr;             // 格式化蓝牙 MAC（XX:XX:XX:XX:XX:XX）
    uint64_t addrU64 = 0;            // 48位蓝牙地址
    bool btRadioConnected = false;   // 系统底层蓝牙无线链路是否已连接
};

struct ScanResult {
    std::vector<BtAudioDevice> devices;
    bool ok = false;
};

class BtAudioConnection {
public:
    BtAudioConnection();
    ~BtAudioConnection();

    BtAudioConnection(const BtAudioConnection&) = delete;
    BtAudioConnection& operator=(const BtAudioConnection&) = delete;

    // 枚举支持 A2DP Sink 音频接收的蓝牙设备（线程安全，可在后台线程调用）
    static std::vector<BtAudioDevice> EnumerateDevices();

    // 查询指定蓝牙 MAC 当前系统级链路状态
    static bool IsBluetoothRadioConnected(uint64_t addrU64, std::wstring* outName = nullptr);

    // 异步连接指定设备；状态变化通过回调通知
    bool Connect(const std::wstring& deviceId);

    // 断开连接并等待后台线程安全退出
    void Disconnect();

    bool IsConnected() const { return connected_.load(); }
    bool IsConnecting() const { return connecting_.load(); }

    // 状态回调（线程安全注册/清除）：在工作线程触发，UI 应仅通过 PostMessage 转发
    using StateCallback = std::function<void(app::ConnState state, const std::wstring& detail)>;
    void SetStateCallback(StateCallback cb);

private:
    void ConnectThread(std::wstring deviceId);
    void Notify(app::ConnState st, const std::wstring& detail = L"");

    std::atomic<bool> connected_{false};
    std::atomic<bool> connecting_{false};
    std::atomic<bool> shouldStop_{false};
    std::thread connectTh_;
    std::mutex cbMtx_;
    StateCallback stateCb_;
};

} // namespace bt_audio

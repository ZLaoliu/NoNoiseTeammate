#pragma once
// bluetooth.h - 蓝牙 A2DP 设备扫描与连接管理
#include "app.h"
#include <thread>
#include <atomic>
#include <mutex>

namespace bt {

// 连接状态
enum class ConnState {
    Disconnected,
    Connecting,
    Connected,
    Disconnecting,
    Failed,
};

// 蓝牙管理器
class BluetoothManager {
public:
    using DeviceList = std::vector<app::BluetoothDevice>;
    using StateCallback = std::function<void(ConnState, const std::wstring&)>;

    BluetoothManager();
    ~BluetoothManager();

    BluetoothManager(const BluetoothManager&) = delete;
    BluetoothManager& operator=(const BluetoothManager&) = delete;

    // 是否拥有可用的蓝牙无线电
    bool IsAvailable();

    // 同步扫描附近蓝牙设备（阻塞调用），结果通过 found 回调逐个返回
    // 返回是否成功开始扫描
    bool StartScan(HWND notifyWnd);

    // 通知系统接受 A2DP 连接（启用音频流）
    bool EnableAudioSink();

    // 连接指定地址的设备（发起 A2DP/AVRCP 连接）
    bool Connect(const std::wstring& address);

    // 断开当前已连接设备
    bool Disconnect();

    // 获取最近一次扫描的设备列表（线程安全）
    DeviceList GetDevices();

    // 当前连接状态
    ConnState GetState() const { return state_; }
    bool IsScanning() const { return scanning_; }
    std::wstring GetConnectedAddress() const;

private:
    void ScanThread(HWND wnd);
    void SetState(ConnState s, const std::wstring& addr = L"");

    std::thread scanTh_;
    std::atomic<bool> scanning_{false};
    std::atomic<ConnState> state_{ConnState::Disconnected};
    std::mutex mtx_;
    DeviceList devices_;
    std::wstring connectedAddr_;
};

} // namespace bt

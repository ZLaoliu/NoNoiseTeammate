#pragma once
// bluetooth.h - 蓝牙设备枚举与连接
// 使用 SetupDi API 枚举设备（避免 MinGW 蓝牙头文件结构体问题）
// 使用 WASAPI MMDevice 激活方式启用/禁用蓝牙音频
#include "app.h"
#include <windows.h>
#include <string>
#include <vector>
#include <mutex>
#include <thread>
#include <atomic>

namespace bt {

// 连接状态
enum class ConnState {
    Disconnected = 0,
    Connecting = 1,
    Connected = 2,
    Failed = 3,
    Disconnecting = 4,
};

class BluetoothManager {
public:
    BluetoothManager();
    ~BluetoothManager();

    bool Init();
    bool IsAvailable() const { return available_; }

    // 扫描已配对设备
    bool StartScan(HWND notifyWnd);
    bool IsScanning() const { return scanning_; }
    app::DeviceList GetDevices();

    // 连接/断开
    bool Connect(const std::wstring& deviceInstanceId);
    bool Disconnect();

    ConnState GetState() const { return state_; }
    std::wstring GetConnectedId() const { return connectedId_; }

private:
    void ScanThread(HWND wnd);
    void SetState(ConnState s, const std::wstring& id = L"");
    void DiagnoseAudioProfiles();

    bool available_ = false;
    std::atomic<bool> scanning_{false};
    std::thread scanTh_;
    std::mutex mtx_;
    app::DeviceList devices_;

    ConnState state_ = ConnState::Disconnected;
    std::wstring connectedId_;  // 已连接设备的实例路径
    std::wstring connectedName_;
};

} // namespace bt

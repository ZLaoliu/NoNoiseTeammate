#pragma once
// app.h - 全局应用定义与工具函数
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include <functional>

namespace app {

// 应用窗口标题
constexpr const wchar_t* kAppTitle = L"不吵队友";
constexpr const wchar_t* kAppClass = L"NoNoiseTeammateWnd";

// 主窗口尺寸
constexpr int kWindowWidth = 520;
constexpr int kWindowHeight = 680;

// 自定义窗口消息
enum : UINT {
    // 蓝牙扫描结果通知（wParam=0, lParam=BluetoothDevice*）
    WM_BT_DEVICE_FOUND = WM_APP + 1,
    // 蓝牙扫描完成
    WM_BT_SCAN_DONE,
    // 蓝牙连接状态变化（wParam=状态, lParam=设备地址）
    WM_BT_CONN_CHANGED,
    // 音频流状态变化
    WM_AUDIO_STATE_CHANGED,
    // 日志消息（lParam=std::wstring*，需由接收方 delete）
    WM_APP_LOG,
};

// 日志回调类型
using LogCallback = std::function<void(const std::wstring&)>;

// 设置日志回调（线程安全，可为 nullptr 取消）
void SetLogCallback(LogCallback cb);

// 蓝牙设备信息
struct BluetoothDevice {
    std::wstring name;
    std::wstring address;       // 形如 "AA:BB:CC:DD:EE:FF"
    std::wstring devicePath;    // 设备接口路径
    uint64_t addressU64 = 0;    // BTH_ADDR 数值
    bool connected = false;
    bool a2dpSupported = false;
};

using DeviceList = std::vector<BluetoothDevice>;

// 工具函数
std::wstring AddressToString(uint64_t addr);
uint64_t StringToAddress(const std::wstring& s);

// 日志（输出到调试器）
void Log(const wchar_t* fmt, ...);

} // namespace app

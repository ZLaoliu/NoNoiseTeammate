#pragma once
// app.h - 全局应用定义、消息与状态枚举
#include <windows.h>

namespace app {

constexpr const wchar_t* kAppTitle = L"不吵队友";
constexpr const wchar_t* kAppClass = L"NoNoiseTeammateWnd_V2";

// 主窗口逻辑尺寸（DPI = 96 基准）
constexpr int kWindowWidth = 360;
constexpr int kWindowHeight = 420;

// 自定义窗口消息
// WPARAM = ConnState, LPARAM = heap wchar_t* status/error text (UI 负责 delete[], 可为 nullptr)
constexpr UINT WM_APP_BT_STATE     = WM_USER + 200;
// WPARAM = AudioState, LPARAM = uint32_t (高16位=是否已绑定会话 0/1, 低16位=音频峰值 0..1000)
constexpr UINT WM_APP_AUDIO_STATUS = WM_USER + 201;
// WPARAM = scanSeq, LPARAM = bt_audio::ScanResult* (UI 负责 delete)
constexpr UINT WM_APP_DEVICES_DONE = WM_USER + 202;

constexpr UINT WM_TRAYICON         = WM_USER + 300;
constexpr UINT WM_RESTORE_REQ      = WM_USER + 400;

enum class ConnState {
    Disconnected = 0,
    Connecting   = 1,
    Connected    = 2
};

enum class AudioState {
    Idle           = 0,
    WaitingSession = 1, // A2DP 已接通，等待手机开始播放或系统创建音频会话
    Streaming      = 2, // 已锁定手机音频会话（可独立调音量/静音）
    Error          = 3
};

} // namespace app

#pragma once
// app.h - 全局应用定义与常量
#include <windows.h>

namespace app {

// 应用窗口标题
constexpr const wchar_t* kAppTitle = L"不吵队友";
constexpr const wchar_t* kAppClass = L"NoNoiseTeammateWnd";

// 主窗口尺寸（圆形窗口外接正方形）
constexpr int kWindowWidth = 300;
constexpr int kWindowHeight = 300;

// 单实例：第二个实例请求把已最小化/隐藏到托盘的窗口恢复显示
constexpr UINT WM_RESTORE_REQ = WM_USER + 400;

} // namespace app

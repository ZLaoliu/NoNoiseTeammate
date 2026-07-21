// main.cpp - 不吵队友 入口
// 功能：通过 A2DP 让手机蓝牙音频在电脑播放，独立音量控制
#include "window.h"
#include <shellscalingapi.h>
#include <windows.h>
#include <gdiplus.h>
#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "gdiplus.lib")

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int cmdShow) {
    // 初始化 GDI+（用于抗锯齿绘制与运行时生成图标/背景）
    ULONG_PTR gdiplusToken = 0;
    {
        Gdiplus::GdiplusStartupInput input;
        input.GdiplusVersion = 1;
        input.DebugEventCallback = nullptr;
        input.SuppressBackgroundThread = FALSE;
        input.SuppressExternalCodecs = FALSE;
        Gdiplus::GdiplusStartup(&gdiplusToken, &input, nullptr);
    }

    // 单实例限制
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"NoNoiseTeammate_SingleInstance_V1");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND hwnd = FindWindowW(app::kAppClass, app::kAppTitle);
        if (hwnd) {
            // 窗口可能在托盘中隐藏（SW_HIDE），无法被跨进程 SetForegroundWindow 直接前置。
            // 改为向主窗口投递“恢复”消息，由其自身线程 ShowWindow + SetForegroundWindow，更可靠。
            PostMessageW(hwnd, app::WM_RESTORE_REQ, 0, 0);
        }
        CloseHandle(hMutex);
        return 0;
    }

    // 高 DPI 支持
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // 初始化 COM（用于 WASAPI / WinRT）
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hr)) return 1;

    int ret = 0;
    {
        win::MainWindow wnd;
        if (wnd.Create()) {
            wnd.Show(cmdShow);
            ret = wnd.MessageLoop();
        }
    }

    CoUninitialize();
    ReleaseMutex(hMutex);
    CloseHandle(hMutex);

    // 关闭 GDI+
    if (gdiplusToken) Gdiplus::GdiplusShutdown(gdiplusToken);

    return ret;
}

// 为 MinGW 静态链接提供入口
#ifdef __MINGW32__
int main() {
    return wWinMain(GetModuleHandleW(nullptr), nullptr,
        GetCommandLineW(), SW_SHOWDEFAULT);
}
#endif

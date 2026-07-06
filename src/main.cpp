// main.cpp - 不吵队友 入口
// 功能：通过 A2DP 让手机蓝牙音频在电脑播放，独立音量控制
#include "window.h"
#include <commctrl.h>
#include <shellscalingapi.h>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shcore.lib")

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int cmdShow) {
    // 高 DPI 支持
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // 初始化公共控件
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES | ICC_TAB_CLASSES;
    InitCommonControlsEx(&icc);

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
    return ret;
}

// 为 MinGW 静态链接提供入口
#ifdef __MINGW32__
int main() {
    return wWinMain(GetModuleHandleW(nullptr), nullptr,
        GetCommandLineW(), SW_SHOWDEFAULT);
}
#endif

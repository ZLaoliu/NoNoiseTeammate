// main.cpp - 不吵队友 入口
#include "window.h"
#include <windows.h>
#include <gdiplus.h>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int cmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"NoNoiseTeammate_SingleInstance_V2");
    DWORD mutexErr = GetLastError();
    if (mutexErr == ERROR_ALREADY_EXISTS || (!hMutex && mutexErr == ERROR_ACCESS_DENIED)) {
        HWND hwnd = FindWindowW(app::kAppClass, app::kAppTitle);
        if (hwnd) {
            AllowSetForegroundWindow(ASFW_ANY);
            PostMessageW(hwnd, app::WM_RESTORE_REQ, 0, 0);
        }
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    Gdiplus::GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    if (Gdiplus::GdiplusStartup(&gdiToken, &gdiInput, nullptr) != Gdiplus::Ok) {
        if (hMutex) {
            ReleaseMutex(hMutex);
            CloseHandle(hMutex);
        }
        return 1;
    }

    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(hrCom) && hrCom != RPC_E_CHANGED_MODE) {
        Gdiplus::GdiplusShutdown(gdiToken);
        if (hMutex) {
            ReleaseMutex(hMutex);
            CloseHandle(hMutex);
        }
        return 1;
    }

    int ret = 0;
    {
        win::MainWindow wnd;
        if (wnd.Create()) {
            wnd.Show(cmdShow);
            ret = wnd.MessageLoop();
        }
    }

    if (SUCCEEDED(hrCom)) CoUninitialize();
    Gdiplus::GdiplusShutdown(gdiToken);
    if (hMutex) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
    }
    return ret;
}

#ifdef __MINGW32__
int main() {
    return wWinMain(GetModuleHandleW(nullptr), nullptr, GetCommandLineW(), SW_SHOWDEFAULT);
}
#endif

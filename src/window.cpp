#include "window.h"
#include <commctrl.h>
#include <shellscalingapi.h>
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")

namespace win {

static MainWindow* g_main = nullptr;

static LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_main) return g_main->WndProc(hwnd, msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

MainWindow::MainWindow() {
    g_main = this;
}

MainWindow::~MainWindow() {
    if (hFont_) DeleteObject(hFont_);
    g_main = nullptr;
}

bool MainWindow::Create() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = app::kAppClass;
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    // 创建字体
    hFont_ = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FF_DONTCARE, L"Microsoft YaHei UI");

    // 计算窗口位置（屏幕居中）
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int x = (sw - app::kWindowWidth) / 2;
    int y = (sh - app::kWindowHeight) / 2;

    hwnd_ = CreateWindowExW(0, app::kAppClass, app::kAppTitle,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        x, y, app::kWindowWidth, app::kWindowHeight,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);

    return hwnd_ != nullptr;
}

void MainWindow::Show(int cmdShow) {
    ShowWindow(hwnd_, cmdShow);
    UpdateWindow(hwnd_);
}

int MainWindow::MessageLoop() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd_, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return static_cast<int>(msg.wParam);
}

LRESULT MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        hwnd_ = hwnd;
        OnCreate();
        return 0;
    case WM_DESTROY:
        OnDestroy();
        PostQuitMessage(0);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_BTN_START: OnStart(); return 0;
        case IDC_BTN_STOP:  OnStop(); return 0;
        case IDC_BTN_REFRESH: OnRefresh(); return 0;
        }
        break;
    case WM_HSCROLL:
        if (reinterpret_cast<HWND>(lp) == hSlider_) {
            int pos = static_cast<int>(SendMessageW(hSlider_, TBM_GETPOS, 0, 0));
            OnVolumeChanged(pos);
        }
        return 0;
    case app::WM_BT_DEVICE_FOUND:
        OnDeviceFound(reinterpret_cast<app::BluetoothDevice*>(lp));
        return 0;
    case app::WM_BT_SCAN_DONE:
        OnScanDone();
        return 0;
    case app::WM_BT_CONN_CHANGED:
        OnConnChanged(static_cast<UINT>(wp),
            reinterpret_cast<const wchar_t*>(lp) ?
            std::wstring(reinterpret_cast<const wchar_t*>(lp)) : L"");
        return 0;
    case app::WM_AUDIO_STATE_CHANGED:
        OnAudioStateChanged(static_cast<UINT>(wp));
        return 0;
    case WM_SIZE: {
        // 简单布局：保持控件位置
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void MainWindow::OnCreate() {
    // 创建设备列表
    hList_ = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTBOXW, L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_HASSTRINGS,
        15, 15, 450, 260, hwnd_, reinterpret_cast<HMENU>(IDC_DEVICE_LIST),
        GetModuleHandleW(nullptr), nullptr);

    // 音量标签
    hVolLabel_ = CreateWindowExW(0, WC_STATICW, L"手机音频音量：",
        WS_CHILD | WS_VISIBLE,
        15, 290, 120, 20, hwnd_,
        reinterpret_cast<HMENU>(IDC_VOLUME_LABEL),
        GetModuleHandleW(nullptr), nullptr);

    // 音量滑块
    hSlider_ = CreateWindowExW(0, TRACKBAR_CLASSW, L"",
        WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS | TBS_TOOLTIPS,
        15, 315, 380, 30, hwnd_,
        reinterpret_cast<HMENU>(IDC_VOLUME_SLIDER),
        GetModuleHandleW(nullptr), nullptr);
    SendMessageW(hSlider_, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
    SendMessageW(hSlider_, TBM_SETPOS, TRUE, 100);
    SendMessageW(hSlider_, TBM_SETTICFREQ, 10, 0);

    // 音量数值
    hVolValue_ = CreateWindowExW(0, WC_STATICW, L"100%",
        WS_CHILD | WS_VISIBLE | SS_RIGHT,
        405, 320, 60, 20, hwnd_,
        reinterpret_cast<HMENU>(IDC_VOLUME_VALUE),
        GetModuleHandleW(nullptr), nullptr);

    // 按钮
    hStart_ = CreateWindowExW(0, WC_BUTTONW, L"开启",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        15, 365, 140, 36, hwnd_,
        reinterpret_cast<HMENU>(IDC_BTN_START),
        GetModuleHandleW(nullptr), nullptr);

    hStop_ = CreateWindowExW(0, WC_BUTTONW, L"停止",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        170, 365, 140, 36, hwnd_,
        reinterpret_cast<HMENU>(IDC_BTN_STOP),
        GetModuleHandleW(nullptr), nullptr);

    hRefresh_ = CreateWindowExW(0, WC_BUTTONW, L"刷新列表",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        325, 365, 140, 36, hwnd_,
        reinterpret_cast<HMENU>(IDC_BTN_REFRESH),
        GetModuleHandleW(nullptr), nullptr);

    // 状态栏
    hStatus_ = CreateWindowExW(0, WC_STATICW, L"就绪",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        15, 415, 450, 24, hwnd_,
        reinterpret_cast<HMENU>(IDC_STATUSBAR),
        GetModuleHandleW(nullptr), nullptr);

    // 应用字体
    for (HWND h : {hList_, hVolLabel_, hSlider_, hVolValue_,
                    hStart_, hStop_, hRefresh_, hStatus_}) {
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(hFont_), TRUE);
    }

    // 初始化音频管理器
    audioMgr_.Init();
    audioMgr_.Start(hwnd_);

    // 自动扫描
    if (!btMgr_.IsAvailable()) {
        UpdateStatus(L"未检测到蓝牙适配器");
    } else {
        UpdateStatus(L"正在扫描蓝牙设备...");
        btMgr_.StartScan(hwnd_);
    }
    UpdateButtons();
}

void MainWindow::OnDestroy() {
    audioMgr_.Stop();
    btMgr_.Disconnect();
}

void MainWindow::OnDeviceFound(app::BluetoothDevice* d) {
    if (!d) return;
    // 添加到本地列表（去重）
    bool exists = false;
    for (auto& dev : devices_) {
        if (dev.addressU64 == d->addressU64) {
            dev = *d;
            exists = true;
            break;
        }
    }
    if (!exists) devices_.push_back(*d);
    UpdateDeviceList();
    delete d;
}

void MainWindow::OnScanDone() {
    // 用蓝牙管理器返回的完整列表覆盖
    devices_ = btMgr_.GetDevices();
    UpdateDeviceList();
    UpdateStatus(L"扫描完成，共 " + std::to_wstring(devices_.size()) + L" 个设备");
    UpdateButtons();
}

void MainWindow::OnConnChanged(UINT state, const std::wstring& addr) {
    connecting_ = false;
    switch (state) {
    case 1: // 已连接
        connectedAddr_ = addr;
        UpdateStatus(L"已连接：" + addr);
        break;
    case 2: // 已断开
        connectedAddr_.clear();
        UpdateStatus(L"已断开");
        break;
    case 3: // 失败
        connectedAddr_.clear();
        UpdateStatus(L"连接失败");
        break;
    }
    UpdateButtons();
}

void MainWindow::OnAudioStateChanged(UINT active) {
    if (active) {
        UpdateStatus(L"检测到 A2DP 音频流，开始播放");
    } else {
        UpdateStatus(L"等待音频流...");
    }
}

void MainWindow::OnStart() {
    int sel = static_cast<int>(SendMessageW(hList_, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(devices_.size())) {
        MessageBoxW(hwnd_, L"请先在列表中选择一个设备", app::kAppTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }
    const auto& dev = devices_[sel];
    connecting_ = true;
    UpdateStatus(L"正在连接 " + dev.name + L" ...");
    UpdateButtons();

    // 在后台线程执行连接
    std::thread([this, addr = dev.address]() {
        bool ok = btMgr_.Connect(addr);
        PostMessage(hwnd_, app::WM_BT_CONN_CHANGED,
            ok ? 1 : 3, reinterpret_cast<LPARAM>(addr.c_str()));
    }).detach();
}

void MainWindow::OnStop() {
    btMgr_.Disconnect();
    connectedAddr_.clear();
    UpdateStatus(L"已停止");
    UpdateButtons();
}

void MainWindow::OnRefresh() {
    SendMessageW(hList_, LB_RESETCONTENT, 0, 0);
    devices_.clear();
    UpdateStatus(L"正在扫描...");
    UpdateButtons();
    btMgr_.StartScan(hwnd_);
}

void MainWindow::OnVolumeChanged(int pos) {
    wchar_t buf[16];
    swprintf(buf, 16, L"%d%%", pos);
    SetWindowTextW(hVolValue_, buf);
    audioMgr_.SetVolume(pos / 100.0f);
}

void MainWindow::UpdateDeviceList() {
    SendMessageW(hList_, LB_RESETCONTENT, 0, 0);
    for (const auto& d : devices_) {
        std::wstring text = d.name;
        if (text.empty()) text = L"(未知设备)";
        text += L"  [" + d.address + L"]";
        if (d.connected) text += L" ✓";
        if (d.a2dpSupported) text += L" (A2DP)";
        SendMessageW(hList_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
    }
}

void MainWindow::UpdateStatus(const std::wstring& text) {
    SetWindowTextW(hStatus_, text.c_str());
}

void MainWindow::UpdateButtons() {
    BOOL enableStart = !connecting_ && connectedAddr_.empty();
    BOOL enableStop = !connecting_ && !connectedAddr_.empty();
    BOOL enableRefresh = !btMgr_.IsAvailable() ? FALSE :
        (connecting_ ? FALSE : TRUE);
    EnableWindow(hStart_, enableStart);
    EnableWindow(hStop_, enableStop);
    EnableWindow(hRefresh_, enableRefresh);
}

} // namespace win

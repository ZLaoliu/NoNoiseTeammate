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
        case IDC_BTN_CLEAR_LOG: OnClearLog(); return 0;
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
    case app::WM_APP_LOG:
        OnLog(*reinterpret_cast<std::wstring*>(lp));
        delete reinterpret_cast<std::wstring*>(lp);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void MainWindow::OnCreate() {
    const int W = app::kWindowWidth;
    // 创建设备列表
    hList_ = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTBOXW, L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_HASSTRINGS,
        15, 15, W - 30, 220, hwnd_, reinterpret_cast<HMENU>(IDC_DEVICE_LIST),
        GetModuleHandleW(nullptr), nullptr);

    // 音量标签
    hVolLabel_ = CreateWindowExW(0, WC_STATICW, L"手机音频音量：",
        WS_CHILD | WS_VISIBLE,
        15, 245, 120, 20, hwnd_,
        reinterpret_cast<HMENU>(IDC_VOLUME_LABEL),
        GetModuleHandleW(nullptr), nullptr);

    // 音量滑块
    hSlider_ = CreateWindowExW(0, TRACKBAR_CLASSW, L"",
        WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS | TBS_TOOLTIPS,
        15, 270, W - 105, 30, hwnd_,
        reinterpret_cast<HMENU>(IDC_VOLUME_SLIDER),
        GetModuleHandleW(nullptr), nullptr);
    SendMessageW(hSlider_, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
    SendMessageW(hSlider_, TBM_SETPOS, TRUE, 100);
    SendMessageW(hSlider_, TBM_SETTICFREQ, 10, 0);

    // 音量数值
    hVolValue_ = CreateWindowExW(0, WC_STATICW, L"100%",
        WS_CHILD | WS_VISIBLE | SS_RIGHT,
        W - 80, 275, 65, 20, hwnd_,
        reinterpret_cast<HMENU>(IDC_VOLUME_VALUE),
        GetModuleHandleW(nullptr), nullptr);

    // 按钮
    int btnY = 315;
    int btnW = (W - 30 - 20) / 3;
    hStart_ = CreateWindowExW(0, WC_BUTTONW, L"开启",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        15, btnY, btnW, 36, hwnd_,
        reinterpret_cast<HMENU>(IDC_BTN_START),
        GetModuleHandleW(nullptr), nullptr);

    hStop_ = CreateWindowExW(0, WC_BUTTONW, L"停止",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        15 + btnW + 10, btnY, btnW, 36, hwnd_,
        reinterpret_cast<HMENU>(IDC_BTN_STOP),
        GetModuleHandleW(nullptr), nullptr);

    hRefresh_ = CreateWindowExW(0, WC_BUTTONW, L"刷新列表",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        15 + (btnW + 10) * 2, btnY, btnW, 36, hwnd_,
        reinterpret_cast<HMENU>(IDC_BTN_REFRESH),
        GetModuleHandleW(nullptr), nullptr);

    // 状态栏
    hStatus_ = CreateWindowExW(0, WC_STATICW, L"就绪",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        15, 360, W - 30, 22, hwnd_,
        reinterpret_cast<HMENU>(IDC_STATUSBAR),
        GetModuleHandleW(nullptr), nullptr);

    // 日志标签和清空按钮
    hLogLabel_ = CreateWindowExW(0, WC_STATICW, L"运行日志：",
        WS_CHILD | WS_VISIBLE,
        15, 390, 80, 20, hwnd_,
        reinterpret_cast<HMENU>(IDC_LOG_LABEL),
        GetModuleHandleW(nullptr), nullptr);

    hClearLog_ = CreateWindowExW(0, WC_BUTTONW, L"清空",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        W - 95, 388, 80, 22, hwnd_,
        reinterpret_cast<HMENU>(IDC_BTN_CLEAR_LOG),
        GetModuleHandleW(nullptr), nullptr);

    // 日志面板（只读多行编辑框）
    hLogPanel_ = CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE |
        ES_READONLY | ES_AUTOVSCROLL,
        15, 415, W - 30, 220, hwnd_,
        reinterpret_cast<HMENU>(IDC_LOG_PANEL),
        GetModuleHandleW(nullptr), nullptr);

    // 使用等宽字体显示日志
    HFONT hMono = CreateFontW(13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FF_DONTCARE, L"Consolas");
    if (hMono) {
        SendMessageW(hLogPanel_, WM_SETFONT, reinterpret_cast<WPARAM>(hMono), TRUE);
    }

    // 应用字体
    for (HWND h : {hList_, hVolLabel_, hSlider_, hVolValue_,
                    hStart_, hStop_, hRefresh_, hStatus_, hLogLabel_, hClearLog_}) {
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(hFont_), TRUE);
    }

    // 设置日志回调：将日志通过 PostMessage 转发到主窗口（线程安全）
    app::SetLogCallback([this](const std::wstring& msg) {
        if (hwnd_) {
            // 复制到堆，PostMessage 异步发送
            auto* p = new std::wstring(msg);
            if (!PostMessage(hwnd_, app::WM_APP_LOG, 0,
                reinterpret_cast<LPARAM>(p))) {
                delete p;
            }
        }
    });

    // 初始化音频管理器
    audioMgr_.Init();
    audioMgr_.Start(hwnd_);

    // 自动扫描
    if (!btMgr_.IsAvailable()) {
        AppendLog(L"[!] 未检测到蓝牙适配器");
        UpdateStatus(L"未检测到蓝牙适配器");
    } else {
        AppendLog(L"[*] 蓝牙适配器就绪，开始扫描已配对设备...");
        UpdateStatus(L"正在扫描已配对设备...");
        btMgr_.StartScan(hwnd_);
    }
    UpdateButtons();
}

void MainWindow::OnDestroy() {
    app::SetLogCallback(nullptr);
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
    UpdateStatus(L"扫描完成，共 " + std::to_wstring(devices_.size()) + L" 个已配对设备");
    UpdateButtons();
}

void MainWindow::OnConnChanged(UINT state, const std::wstring& addr) {
    connecting_ = false;
    switch (state) {
    case 1: // 已连接
        connectedAddr_ = addr;
        UpdateStatus(L"蓝牙已连接，请在手机选择音频输出到电脑");
        AppendLog(L"[BT] 蓝牙连接成功，请在手机端选择媒体音频输出到电脑");
        break;
    case 2: // 已断开
        connectedAddr_.clear();
        UpdateStatus(L"已断开");
        AppendLog(L"[BT] 蓝牙已断开");
        break;
    case 3: // 失败
        connectedAddr_.clear();
        UpdateStatus(L"连接失败，请查看日志详情");
        AppendLog(L"[BT] 连接失败");
        break;
    }
    UpdateButtons();
}

void MainWindow::OnAudioStateChanged(UINT active) {
    if (active) {
        std::wstring name = audioMgr_.GetEndpointName();
        if (name.empty()) name = L"未知设备";
        UpdateStatus(L"已连接音频流: " + name);
        AppendLog(L"[Audio] 音频流已建立: " + name);
    } else {
        UpdateStatus(L"等待音频流...");
        AppendLog(L"[Audio] 音频流已断开");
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
    if (btMgr_.IsScanning()) return;
    SendMessageW(hList_, LB_RESETCONTENT, 0, 0);
    devices_.clear();
    AppendLog(L"[*] 开始重新扫描...");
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
    bool busy = connecting_ || btMgr_.IsScanning();
    bool connected = !connectedAddr_.empty();
    // 开启：空闲且未连接时可用
    BOOL enableStart = !busy && !connected;
    // 停止：已连接时可用
    BOOL enableStop = !connecting_ && connected;
    // 刷新：扫描中禁用，连接中也禁用（避免干扰）
    BOOL enableRefresh = !busy && !connected && btMgr_.IsAvailable();
    EnableWindow(hStart_, enableStart);
    EnableWindow(hStop_, enableStop);
    EnableWindow(hRefresh_, enableRefresh);
}

void MainWindow::AppendLog(const std::wstring& msg) {
    // 加时间戳
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t ts[16];
    swprintf(ts, 16, L"%02d:%02d:%02d ", st.wHour, st.wMinute, st.wSecond);
    std::wstring line = ts + msg + L"\r\n";

    // 追加到日志面板
    int len = GetWindowTextLengthW(hLogPanel_);
    SendMessageW(hLogPanel_, EM_SETSEL, len, len);
    SendMessageW(hLogPanel_, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(line.c_str()));

    // 限制日志长度（保留最后 32KB）
    if (len > 32768) {
        wchar_t* buf = new wchar_t[len + 1];
        GetWindowTextW(hLogPanel_, buf, len + 1);
        std::wstring s(buf);
        delete[] buf;
        if (s.size() > 16384) {
            s = s.substr(s.size() - 16384);
            SetWindowTextW(hLogPanel_, s.c_str());
        }
    }
}

void MainWindow::OnLog(const std::wstring& msg) {
    AppendLog(msg);
}

void MainWindow::OnClearLog() {
    SetWindowTextW(hLogPanel_, L"");
}

} // namespace win

// window.cpp - 主窗口实现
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

    hFont_ = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FF_DONTCARE, L"Microsoft YaHei UI");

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
        case IDC_AUDIO_OUTPUT_COMBO:
            if (HIWORD(wp) == CBN_SELCHANGE) OnAudioOutputChanged((int)SendMessageW(hAudioOutputCombo_, CB_GETCURSEL, 0, 0));
            return 0;
        }
        break;
    case WM_HSCROLL:
        if (reinterpret_cast<HWND>(lp) == hSlider_) {
            int pos = static_cast<int>(SendMessageW(hSlider_, TBM_GETPOS, 0, 0));
            OnVolumeChanged(pos);
        }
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

    hList_ = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTBOXW, L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_NOTIFY | LBS_HASSTRINGS,
        15, 15, W - 30, 220, hwnd_, reinterpret_cast<HMENU>(IDC_DEVICE_LIST),
        GetModuleHandleW(nullptr), nullptr);

    hVolLabel_ = CreateWindowExW(0, WC_STATICW, L"手机音频音量：",
        WS_CHILD | WS_VISIBLE,
        15, 245, 120, 20, hwnd_,
        reinterpret_cast<HMENU>(IDC_VOLUME_LABEL),
        GetModuleHandleW(nullptr), nullptr);

    hSlider_ = CreateWindowExW(0, TRACKBAR_CLASSW, L"",
        WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_AUTOTICKS | TBS_TOOLTIPS,
        15, 270, W - 105, 30, hwnd_,
        reinterpret_cast<HMENU>(IDC_VOLUME_SLIDER),
        GetModuleHandleW(nullptr), nullptr);
    SendMessageW(hSlider_, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
    SendMessageW(hSlider_, TBM_SETPOS, TRUE, 100);
    SendMessageW(hSlider_, TBM_SETTICFREQ, 10, 0);

    hVolValue_ = CreateWindowExW(0, WC_STATICW, L"100%",
        WS_CHILD | WS_VISIBLE | SS_RIGHT,
        W - 80, 275, 65, 20, hwnd_,
        reinterpret_cast<HMENU>(IDC_VOLUME_VALUE),
        GetModuleHandleW(nullptr), nullptr);

    // 输出设备选择
    CreateWindowExW(0, WC_STATICW, L"输出设备：",
        WS_CHILD | WS_VISIBLE,
        15, 310, 80, 20, hwnd_, nullptr,
        GetModuleHandleW(nullptr), nullptr);

    hAudioOutputCombo_ = CreateWindowExW(0, WC_COMBOBOXW, L"",
        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        95, 308, W - 110, 200, hwnd_,
        reinterpret_cast<HMENU>(IDC_AUDIO_OUTPUT_COMBO),
        GetModuleHandleW(nullptr), nullptr);

    int btnY = 340;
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

    hStatus_ = CreateWindowExW(0, WC_STATICW, L"就绪",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        15, 385, W - 30, 22, hwnd_,
        reinterpret_cast<HMENU>(IDC_STATUSBAR),
        GetModuleHandleW(nullptr), nullptr);

    hLogLabel_ = CreateWindowExW(0, WC_STATICW, L"运行日志：",
        WS_CHILD | WS_VISIBLE,
        15, 415, 80, 20, hwnd_,
        reinterpret_cast<HMENU>(IDC_LOG_LABEL),
        GetModuleHandleW(nullptr), nullptr);

    hClearLog_ = CreateWindowExW(0, WC_BUTTONW, L"清空",
        WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
        W - 95, 413, 80, 22, hwnd_,
        reinterpret_cast<HMENU>(IDC_BTN_CLEAR_LOG),
        GetModuleHandleW(nullptr), nullptr);

    hLogPanel_ = CreateWindowExW(WS_EX_CLIENTEDGE, WC_EDITW, L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE |
        ES_READONLY | ES_AUTOVSCROLL,
        15, 440, W - 30, 220, hwnd_,
        reinterpret_cast<HMENU>(IDC_LOG_PANEL),
        GetModuleHandleW(nullptr), nullptr);

    HFONT hMono = CreateFontW(13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, FF_DONTCARE, L"Consolas");
    if (hMono) {
        SendMessageW(hLogPanel_, WM_SETFONT, reinterpret_cast<WPARAM>(hMono), TRUE);
    }

    for (HWND h : {hList_, hVolLabel_, hSlider_, hVolValue_,
                    hStart_, hStop_, hRefresh_, hStatus_, hLogLabel_, hClearLog_,
                    hAudioOutputCombo_}) {
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(hFont_), TRUE);
    }

    app::SetLogCallback([this](const std::wstring& msg) {
        if (hwnd_) {
            auto* p = new std::wstring(msg);
            if (!PostMessage(hwnd_, app::WM_APP_LOG, 0,
                reinterpret_cast<LPARAM>(p))) {
                delete p;
            }
        }
    });

    // 初始化音频播放器（用于后续音量控制或备用方案）
    audioPlayer_.Init();
    audioPlayer_.Start();

    // 初始化 BtAudioConnection 并自动扫描
    AppendLog(L"[*] 正在初始化蓝牙音频...");
    if (btAudio_.Init()) {
        AppendLog(L"[*] 初始化成功，正在扫描设备...");
        UpdateStatus(L"正在扫描设备...");
        RefreshDevices();
    } else {
        AppendLog(L"[!] 蓝牙音频初始化失败");
        UpdateStatus(L"初始化失败");
        EnableWindow(hStart_, FALSE);
        EnableWindow(hRefresh_, FALSE);
    }

    LoadAudioOutputDevices();
}

void MainWindow::OnDestroy() {
    app::SetLogCallback(nullptr);
    btAudio_.Disconnect();
    audioPlayer_.Stop();
}

void MainWindow::RefreshDevices() {
    refreshing_ = true;
    UpdateButtons();

    devices_ = btAudio_.EnumerateDevices();
    UpdateDeviceList();

    refreshing_ = false;
    UpdateStatus(L"扫描完成，共 " + std::to_wstring(devices_.size()) + L" 个设备");
    AppendLog(L"[*] 扫描完成，发现 " + std::to_wstring(devices_.size()) + L" 个设备");
    UpdateButtons();
}

void MainWindow::OnStart() {
    if (connecting_ || btAudio_.IsConnected()) return;

    int sel = static_cast<int>(SendMessageW(hList_, LB_GETCURSEL, 0, 0));
    if (sel < 0 || sel >= static_cast<int>(devices_.size())) {
        MessageBoxW(hwnd_, L"请先在列表中选择一个设备", app::kAppTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }

    const auto& dev = devices_[sel];
    AppendLog(L"[*] 选中设备: " + dev.name + L" [" + dev.btAddr + L"]");

    connecting_ = true;
    UpdateStatus(L"正在连接...");
    UpdateButtons();

    bool ok = btAudio_.Connect(dev.id);
    if (!ok) {
        connecting_ = false;
        AppendLog(L"[!] 连接启动失败");
        UpdateStatus(L"连接失败");
        UpdateButtons();
        return;
    }

    // 轮询连接状态（简单处理，后续可改为事件）
    std::thread([this, devName = dev.name]() {
        for (int i = 0; i < 600; i++) { // 最多等60秒
            if (btAudio_.IsConnected()) {
                PostMessageW(hwnd_, WM_USER + 200, 0, 0);
                return;
            }
            Sleep(100);
        }
        PostMessageW(hwnd_, WM_USER + 201, 0, 0);
    }).detach();
}

void MainWindow::OnStop() {
    btAudio_.Disconnect();
    btVolume_.Release();
    connecting_ = false;
    UpdateStatus(L"已停止");
    AppendLog(L"[*] 已停止");
    UpdateButtons();
}

void MainWindow::OnVolumeChanged(int pos) {
    wchar_t buf[16];
    swprintf(buf, 16, L"%d%%", pos);
    SetWindowTextW(hVolValue_, buf);

    // 优先控制蓝牙设备音量
    if (btVolume_.IsBound()) {
        btVolume_.SetVolume(pos / 100.0f);
    } else {
        // 未绑定蓝牙设备时，控制播放器音量（备用）
        audioPlayer_.SetVolume(pos / 100.0f);
    }
}

void MainWindow::OnRefresh() {
    if (refreshing_ || connecting_ || btAudio_.IsConnected()) return;
    SendMessageW(hList_, LB_RESETCONTENT, 0, 0);
    devices_.clear();
    UpdateStatus(L"正在扫描...");
    AppendLog(L"[*] 正在扫描设备...");
    RefreshDevices();
}

void MainWindow::UpdateDeviceList() {
    SendMessageW(hList_, LB_RESETCONTENT, 0, 0);
    for (const auto& d : devices_) {
        std::wstring text = d.name;
        if (text.empty()) text = L"(未知设备)";
        if (!d.btAddr.empty()) text += L"  [" + d.btAddr + L"]";
        SendMessageW(hList_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
    }
}

void MainWindow::UpdateStatus(const std::wstring& text) {
    SetWindowTextW(hStatus_, text.c_str());
}

void MainWindow::UpdateButtons() {
    bool busy = refreshing_ || connecting_;
    bool active = btAudio_.IsConnected();
    BOOL enableStart = !busy && !active && !devices_.empty();
    BOOL enableStop = !refreshing_ && (active || connecting_);
    BOOL enableRefresh = !busy && !active && !connecting_;
    EnableWindow(hStart_, enableStart);
    EnableWindow(hStop_, enableStop);
    EnableWindow(hRefresh_, enableRefresh);
}

void MainWindow::AppendLog(const std::wstring& msg) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t ts[16];
    swprintf(ts, 16, L"%02d:%02d:%02d ", st.wHour, st.wMinute, st.wSecond);
    std::wstring line = ts + msg + L"\r\n";

    int len = GetWindowTextLengthW(hLogPanel_);
    SendMessageW(hLogPanel_, EM_SETSEL, len, len);
    SendMessageW(hLogPanel_, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(line.c_str()));

    // 限制日志长度
    if (len > 32768) {
        int newLen = GetWindowTextLengthW(hLogPanel_);
        if (newLen > 16384) {
            std::wstring s;
            s.resize(newLen + 1);
            GetWindowTextW(hLogPanel_, &s[0], newLen + 1);
            s.resize(wcslen(s.c_str()));
            if (s.size() > 8192) {
                s = s.substr(s.size() - 8192);
                SetWindowTextW(hLogPanel_, s.c_str());
            }
        }
    }
}

void MainWindow::OnLog(const std::wstring& msg) {
    AppendLog(msg);
    // 检测连接状态变化
    if (msg.find(L"连接成功") != std::wstring::npos) {
        connecting_ = false;
        UpdateStatus(L"已连接 - 音频播放中");
        UpdateButtons();

        // 绑定音量控制（延迟一会，等音频设备就绪）
        int sel = static_cast<int>(SendMessageW(hList_, LB_GETCURSEL, 0, 0));
        if (sel >= 0 && sel < static_cast<int>(devices_.size())) {
            const auto& dev = devices_[sel];
            // 延迟绑定，等系统创建音频设备
            std::thread([this, name = dev.name, addr = dev.btAddr]() {
                Sleep(3000);
                audio::BtVolumeControl::ListAllRenderDevices();
                audio::BtVolumeControl::ListAllSessions();

                for (int i = 0; i < 30; i++) {
                    Sleep(1000);
                    if (btVolume_.BindToDevice(name, addr)) {
                        // 绑定成功，设置当前音量
                        int pos = static_cast<int>(SendMessageW(hSlider_, TBM_GETPOS, 0, 0));
                        btVolume_.SetVolume(pos / 100.0f);
                        break;
                    }
                }
            }).detach();
        }
    } else if (msg.find(L"失败") != std::wstring::npos && connecting_) {
        connecting_ = false;
        UpdateStatus(L"连接失败");
        UpdateButtons();
    }
}

void MainWindow::OnClearLog() {
    SetWindowTextW(hLogPanel_, L"");
}

void MainWindow::LoadAudioOutputDevices() {
    audioDevices_ = audio::EnumRenderDevices();
    SendMessageW(hAudioOutputCombo_, CB_RESETCONTENT, 0, 0);
    int defaultSel = 0;
    for (size_t i = 0; i < audioDevices_.size(); i++) {
        std::wstring name = audioDevices_[i].name;
        if (audioDevices_[i].isDefault) {
            name += L" (默认)";
            defaultSel = (int)i;
        }
        SendMessageW(hAudioOutputCombo_, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
    }
    if (!audioDevices_.empty()) {
        SendMessageW(hAudioOutputCombo_, CB_SETCURSEL, defaultSel, 0);
    }
}

void MainWindow::OnAudioOutputChanged(int sel) {
    if (sel < 0 || sel >= static_cast<int>(audioDevices_.size())) return;
    audio::SetDefaultRenderDevice(audioDevices_[sel].id);
    LoadAudioOutputDevices();
}

} // namespace win

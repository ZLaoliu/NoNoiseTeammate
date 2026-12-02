// window.cpp - 主窗口 UI 与业务逻辑实现
#include "window.h"
#include "resource.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwctype>

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

namespace {

constexpr UINT kCmdTrayExit = WM_USER + 450;
const wchar_t* kRegKey = L"Software\\NoNoiseTeammate";

void RegSetStr(const wchar_t* name, const std::wstring& val) {
    HKEY hk = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, nullptr,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &hk, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(hk, name, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(val.c_str()),
                       static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(hk);
    }
}

std::wstring RegGetStr(const wchar_t* name) {
    HKEY hk = nullptr;
    std::wstring out;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegKey, 0, KEY_QUERY_VALUE, &hk) == ERROR_SUCCESS) {
        DWORD type = 0, size = 0;
        if (RegQueryValueExW(hk, name, nullptr, &type, nullptr, &size) == ERROR_SUCCESS &&
            type == REG_SZ && size > 0 && size <= 32768) {
            const size_t chars = (size + sizeof(wchar_t) - 1) / sizeof(wchar_t);
            out.resize(chars);
            DWORD bufBytes = static_cast<DWORD>(chars * sizeof(wchar_t));
            if (RegQueryValueExW(hk, name, nullptr, &type,
                                 reinterpret_cast<BYTE*>(out.data()), &bufBytes) == ERROR_SUCCESS) {
                while (!out.empty() && out.back() == L'\0') out.pop_back();
            } else {
                out.clear();
            }
        }
        RegCloseKey(hk);
    }
    return out;
}

void RegSetFloat(const wchar_t* name, float v) {
    wchar_t buf[32];
    swprintf(buf, 32, L"%.4f", v);
    RegSetStr(name, buf);
}

float RegGetFloat(const wchar_t* name, float def) {
    std::wstring s = RegGetStr(name);
    if (s.empty()) return def;
    wchar_t* endPtr = nullptr;
    float parsed = wcstof(s.c_str(), &endPtr);
    if (endPtr == s.c_str() || std::isnan(parsed) || std::isinf(parsed)) return def;
    return parsed;
}

Gdiplus::Color C(BYTE a, BYTE r, BYTE g, BYTE b) {
    return Gdiplus::Color(a, r, g, b);
}

void AddRoundRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rc, float radius) {
    float d = radius * 2.0f;
    if (d > rc.Width) d = rc.Width;
    if (d > rc.Height) d = rc.Height;
    if (d <= 0.5f) {
        path.AddRectangle(rc);
        return;
    }
    path.AddArc(rc.X, rc.Y, d, d, 180.0f, 90.0f);
    path.AddArc(rc.X + rc.Width - d, rc.Y, d, d, 270.0f, 90.0f);
    path.AddArc(rc.X + rc.Width - d, rc.Y + rc.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(rc.X, rc.Y + rc.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillRoundRect(Gdiplus::Graphics* g, const Gdiplus::RectF& rc, float radius,
                   Gdiplus::Color fill, Gdiplus::Color border, float borderW = 1.0f) {
    Gdiplus::GraphicsPath path;
    AddRoundRectPath(path, rc, radius);
    Gdiplus::SolidBrush br(fill);
    g->FillPath(&br, &path);
    if (border.GetAlpha() > 0 && borderW > 0.0f) {
        Gdiplus::Pen pen(border, borderW);
        g->DrawPath(&pen, &path);
    }
}

void DrawTextBox(Gdiplus::Graphics* g, const wchar_t* text, const Gdiplus::Font* font,
                 const Gdiplus::RectF& rc, Gdiplus::StringAlignment hAlign,
                 Gdiplus::StringAlignment vAlign, Gdiplus::Color color) {
    if (!text || !font) return;
    Gdiplus::StringFormat sf;
    sf.SetAlignment(hAlign);
    sf.SetLineAlignment(vAlign);
    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    Gdiplus::SolidBrush br(color);
    g->DrawString(text, -1, font, rc, &sf, &br);
}

bool PtInRectF(const Gdiplus::RectF& rc, int x, int y) {
    float fx = static_cast<float>(x);
    float fy = static_cast<float>(y);
    return fx >= rc.X && fx <= rc.X + rc.Width && fy >= rc.Y && fy <= rc.Y + rc.Height;
}

} // namespace

namespace win {

static MainWindow* g_main = nullptr;
static UINT s_wmTaskbarCreated = 0;

MainWindow::MainWindow() {
    g_main = this;
    s_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
}

MainWindow::~MainWindow() {
    if (scanTh_.joinable()) scanTh_.join();
    DisposeBackBuffer();
    DisposeFonts();
    ReleaseAppIcons();
    g_main = nullptr;
}

bool MainWindow::Create() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
        if (g_main) return g_main->WndProc(h, m, w, l);
        return DefWindowProcW(h, m, w, l);
    };
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = app::kAppClass;

    POINT cursor{};
    GetCursorPos(&cursor);
    HMONITOR hMon = MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hMon, &mi);

    dpi_ = static_cast<int>(GetDpiForSystem());
    LoadAppIcons();
    RecreateFonts();
    wc.hIcon = hIconBig_;
    wc.hIconSm = hIconSmall_;
    RegisterClassExW(&wc);

    int winW = Scale(app::kWindowWidth);
    int winH = Scale(app::kWindowHeight);
    int x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - winW) / 2;
    int y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - winH) / 2;

    hwnd_ = CreateWindowExW(
        WS_EX_APPWINDOW,
        app::kAppClass, app::kAppTitle,
        WS_POPUP | WS_CLIPCHILDREN,
        x, y, winW, winH,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);

    if (hwnd_) {
        if (hIconBig_) SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hIconBig_));
        if (hIconSmall_) SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hIconSmall_));
    }
    return hwnd_ != nullptr;
}

void MainWindow::Show(int cmdShow) {
    ShowWindow(hwnd_, cmdShow);
    UpdateWindow(hwnd_);
}

int MainWindow::MessageLoop() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

LRESULT MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (s_wmTaskbarCreated && msg == s_wmTaskbarCreated && trayAdded_) {
        trayAdded_ = false;
        AddTrayIcon();
        return 0;
    }

    switch (msg) {
    case WM_CREATE:
        hwnd_ = hwnd;
        OnCreate();
        return 0;
    case WM_DESTROY:
        OnDestroy();
        PostQuitMessage(0);
        return 0;
    case WM_CLOSE:
        if (!reallyClosing_) {
            HideToTray();
            return 0;
        }
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        OnPaint(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_SIZE:
        OnSize();
        return 0;
    case WM_DPICHANGED:
        OnDpiChanged(LOWORD(wp), reinterpret_cast<const RECT*>(lp));
        return 0;
    case WM_NCHITTEST: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(hwnd, &pt);
        return OnNcHitTest(pt.x, pt.y);
    }
    case WM_MOUSEMOVE:
        OnMouseMove(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_MOUSELEAVE:
        OnMouseLeave();
        return 0;
    case WM_LBUTTONDOWN:
        OnLButtonDown(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_LBUTTONUP:
        OnLButtonUp(GET_X_LPARAM(lp), GET_Y_LPARAM(lp));
        return 0;
    case WM_CAPTURECHANGED:
        OnCaptureChanged();
        return 0;
    case WM_MOUSEWHEEL:
        OnMouseWheel(GET_WHEEL_DELTA_WPARAM(wp));
        return 0;
    case app::WM_TRAYICON:
        OnTrayIcon(lp);
        return 0;
    case app::WM_RESTORE_REQ:
        RestoreFromTray();
        return 0;
    case kCmdTrayExit:
        reallyClosing_ = true;
        RemoveTrayIcon();
        DestroyWindow(hwnd_);
        return 0;

    case app::WM_APP_BT_STATE: {
        auto st = static_cast<app::ConnState>(wp);
        auto* pText = reinterpret_cast<wchar_t*>(lp);
        std::wstring detail = pText ? pText : L"";
        delete[] pText;

        // 防止 OnStop() 后队列里的迟到连接成功消息重新拉起状态
        if (st == app::ConnState::Connected && !btAudio_.IsConnected()) return 0;
        if (st == app::ConnState::Connecting && !btAudio_.IsConnecting() && !btAudio_.IsConnected()) return 0;

        connState_ = st;
        if (!detail.empty()) statusDetail_ = detail;

        if (st == app::ConnState::Connected) {
            if (selectedDevice_ >= 0 && selectedDevice_ < static_cast<int>(devices_.size())) {
                const auto& dev = devices_[selectedDevice_];
                RegSetStr(L"LastDeviceId", dev.id);
                btVolume_.Start(dev.name, dev.btAddr, selectedRenderId_, volume_, muted_);
            }
            audioState_ = app::AudioState::WaitingSession;
            sessionBound_ = false;
        } else if (st == app::ConnState::Disconnected) {
            btVolume_.Stop();
            audioState_ = app::AudioState::Idle;
            sessionBound_ = false;
            audioPeak_ = 0.0f;
        }
        UpdateTrayTip();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case app::WM_APP_AUDIO_STATUS: {
        if (connState_ != app::ConnState::Connected) return 0;
        auto newState = static_cast<app::AudioState>(wp);
        uint32_t packed = static_cast<uint32_t>(lp);
        bool newBound = ((packed >> 16) & 1U) != 0;
        float newPeak = static_cast<float>(packed & 0xFFFFU) / 1000.0f;

        bool changed = (newState != audioState_) || (newBound != sessionBound_) ||
                       (std::fabs(newPeak - audioPeak_) >= 0.02f) ||
                       (newPeak == 0.0f && audioPeak_ > 0.0f);
        audioState_ = newState;
        sessionBound_ = newBound;
        audioPeak_ = newPeak;
        if (changed) InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case app::WM_APP_DEVICES_DONE: {
        auto* res = reinterpret_cast<bt_audio::ScanResult*>(lp);
        OnDevicesScanned(wp, res);
        delete res;
        return 0;
    }
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ============ 字体与 DWM ============
void MainWindow::DisposeFonts() {
    delete fontTitle_;     fontTitle_ = nullptr;
    delete fontCardTitle_; fontCardTitle_ = nullptr;
    delete fontDevice_;    fontDevice_ = nullptr;
    delete fontSub_;       fontSub_ = nullptr;
    delete fontBadge_;     fontBadge_ = nullptr;
    delete fontPercent_;   fontPercent_ = nullptr;
    delete fontBtn_;       fontBtn_ = nullptr;
}

void MainWindow::RecreateFonts() {
    DisposeFonts();
    auto mk = [&](float px, int style) -> Gdiplus::Font* {
        return new Gdiplus::Font(L"Microsoft YaHei UI", ScaleF(px), style, Gdiplus::UnitPixel);
    };
    fontTitle_     = mk(16.0f, Gdiplus::FontStyleBold);
    fontCardTitle_ = mk(12.5f, Gdiplus::FontStyleBold);
    fontDevice_    = mk(16.5f, Gdiplus::FontStyleBold);
    fontSub_       = mk(12.0f, Gdiplus::FontStyleRegular);
    fontBadge_     = mk(11.0f, Gdiplus::FontStyleBold);
    fontPercent_   = mk(15.0f, Gdiplus::FontStyleBold);
    fontBtn_       = mk(15.5f, Gdiplus::FontStyleBold);
}

void MainWindow::ConfigureDwmWindow() {
    if (!hwnd_) return;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    DWORD cornerPref = DWMWCP_ROUND;
    HRESULT hr = DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE,
                                       &cornerPref, sizeof(cornerPref));
    if (SUCCEEDED(hr)) {
        dwmRounded_ = true;
        SetWindowRgn(hwnd_, nullptr, TRUE);
    } else {
        dwmRounded_ = false;
        RECT rc{};
        GetWindowRect(hwnd_, &rc);
        int d = Scale(14) * 2;
        HRGN rgn = CreateRoundRectRgn(0, 0, rc.right - rc.left + 1, rc.bottom - rc.top + 1, d, d);
        if (rgn && !SetWindowRgn(hwnd_, rgn, TRUE)) {
            DeleteObject(rgn);
        }
    }
}

void MainWindow::OnDpiChanged(UINT newDpi, const RECT* prc) {
    dpi_ = static_cast<int>(newDpi);
    RecreateFonts();
    LoadAppIcons();
    if (hwnd_) {
        SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hIconBig_));
        SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hIconSmall_));
    }
    if (prc) {
        SetWindowPos(hwnd_, nullptr, prc->left, prc->top,
                     prc->right - prc->left, prc->bottom - prc->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    OnSize();
    ConfigureDwmWindow();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ============ 图标与托盘 ============
void MainWindow::LoadAppIcons() {
    HICON oldBig = ownsIconBig_ ? hIconBig_ : nullptr;
    HICON oldSm = ownsIconSmall_ ? hIconSmall_ : nullptr;

    HMODULE mod = GetModuleHandleW(nullptr);
    UINT effDpi = static_cast<UINT>(dpi_ > 0 ? dpi_ : 96);
    int bigW = GetSystemMetricsForDpi(SM_CXICON, effDpi);
    int smW = GetSystemMetricsForDpi(SM_CXSMICON, effDpi);

    hIconBig_ = reinterpret_cast<HICON>(LoadImageW(
        mod, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, bigW, bigW, LR_DEFAULTCOLOR));
    if (hIconBig_) ownsIconBig_ = true;
    else { hIconBig_ = LoadIconW(nullptr, IDI_APPLICATION); ownsIconBig_ = false; }

    hIconSmall_ = reinterpret_cast<HICON>(LoadImageW(
        mod, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, smW, smW, LR_DEFAULTCOLOR));
    if (hIconSmall_) ownsIconSmall_ = true;
    else { hIconSmall_ = LoadIconW(nullptr, IDI_APPLICATION); ownsIconSmall_ = false; }

    if (hwnd_) {
        SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hIconBig_));
        SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hIconSmall_));
    }
    if (oldBig) DestroyIcon(oldBig);
    if (oldSm) DestroyIcon(oldSm);
}

void MainWindow::ReleaseAppIcons() {
    if (hIconBig_ && ownsIconBig_) DestroyIcon(hIconBig_);
    if (hIconSmall_ && ownsIconSmall_) DestroyIcon(hIconSmall_);
    hIconBig_ = nullptr;
    hIconSmall_ = nullptr;
    ownsIconBig_ = false;
    ownsIconSmall_ = false;
}

void MainWindow::AddTrayIcon() {
    if (trayAdded_ || !hwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = app::WM_TRAYICON;
    nid.hIcon = hIconSmall_ ? hIconSmall_ : LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"不吵队友");
    Shell_NotifyIconW(NIM_ADD, &nid);
    trayAdded_ = true;
    UpdateTrayTip();
}

void MainWindow::UpdateTrayTip() {
    if (!trayAdded_ || !hwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_TIP;

    std::wstring tip = L"不吵队友 · ";
    if (connState_ == app::ConnState::Connected &&
        selectedDevice_ >= 0 && selectedDevice_ < static_cast<int>(devices_.size())) {
        tip += L"已连接 " + SimplifyDeviceName(devices_[selectedDevice_].name);
        if (muted_) tip += L" (已静音)";
        else {
            wchar_t buf[24];
            swprintf(buf, 24, L" (%d%%)", static_cast<int>(volume_ * 100.0f + 0.5f));
            tip += buf;
        }
    } else if (connState_ == app::ConnState::Connecting) {
        tip += L"正在连接…";
    } else {
        tip += L"未连接";
    }
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void MainWindow::RemoveTrayIcon() {
    if (!trayAdded_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayAdded_ = false;
}

void MainWindow::DisposeBackBuffer() {
    delete backBmp_;
    backBmp_ = nullptr;
    backBmpW_ = 0;
    backBmpH_ = 0;
}

void MainWindow::HideToTray() {
    ShowWindow(hwnd_, SW_HIDE);
    DisposeBackBuffer();
    SetProcessWorkingSetSize(GetCurrentProcess(),
                             static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
}

void MainWindow::RestoreFromTray() {
    ShowWindow(hwnd_, SW_SHOW);
    ShowWindow(hwnd_, SW_RESTORE);
    SetForegroundWindow(hwnd_);
}

void MainWindow::OnTrayIcon(LPARAM lp) {
    if (lp == WM_LBUTTONUP) RestoreFromTray();
    else if (lp == WM_RBUTTONUP) OnTrayMenu();
}

void MainWindow::OnTrayMenu() {
    if (menuOpen_) return;
    menuOpen_ = true;

    HMENU hMenu = CreatePopupMenu();
    AppendMenuW(hMenu, MF_STRING, 1, L"显示主窗口");
    if (connState_ == app::ConnState::Connected) {
        AppendMenuW(hMenu, MF_STRING, 3, L"断开手机音频");
    } else if (connState_ == app::ConnState::Connecting) {
        AppendMenuW(hMenu, MF_STRING, 3, L"取消连接");
    }
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 2, L"退出程序");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(hMenu);
    menuOpen_ = false;

    if (!IsWindow(hwnd_)) return;
    if (cmd == 1) RestoreFromTray();
    else if (cmd == 3) OnStop();
    else if (cmd == 2) PostMessageW(hwnd_, kCmdTrayExit, 0, 0);
}

// ============ 布局 ============
void MainWindow::OnSize() {
    if (IsIconic(hwnd_)) return;
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    const float W = static_cast<float>(rc.right);
    const float margin = ScaleF(18.0f);
    const float cardW = W - margin * 2.0f;

    float btnSz = ScaleF(28.0f);
    rcClose_ = Gdiplus::RectF(W - margin - btnSz, ScaleF(12.0f), btnSz, btnSz);
    rcMin_   = Gdiplus::RectF(rcClose_.X - ScaleF(8.0f) - btnSz, ScaleF(12.0f), btnSz, btnSz);

    rcDevCard_   = Gdiplus::RectF(margin, ScaleF(54.0f), cardW, ScaleF(112.0f));
    rcRefresh_   = Gdiplus::RectF(rcDevCard_.X + cardW - ScaleF(74.0f), rcDevCard_.Y + ScaleF(10.0f),
                                  ScaleF(62.0f), ScaleF(24.0f));
    rcNext_      = Gdiplus::RectF(rcDevCard_.X + cardW - ScaleF(38.0f), rcDevCard_.Y + ScaleF(56.0f),
                                  ScaleF(26.0f), ScaleF(28.0f));
    rcPrev_      = Gdiplus::RectF(rcNext_.X - ScaleF(30.0f), rcNext_.Y, ScaleF(26.0f), ScaleF(28.0f));
    float devBoxRight = (devices_.size() > 1) ? (rcPrev_.X - ScaleF(6.0f)) : (rcDevCard_.X + cardW - ScaleF(12.0f));
    rcDeviceBox_ = Gdiplus::RectF(rcDevCard_.X + ScaleF(10.0f), rcDevCard_.Y + ScaleF(40.0f),
                                  std::max(ScaleF(120.0f), devBoxRight - (rcDevCard_.X + ScaleF(10.0f))),
                                  ScaleF(60.0f));

    rcVolCard_     = Gdiplus::RectF(margin, ScaleF(234.0f), cardW, ScaleF(124.0f));
    rcOutCard_     = Gdiplus::RectF(margin, ScaleF(176.0f), cardW, ScaleF(48.0f));
    rcOutBox_      = Gdiplus::RectF(rcOutCard_.X + ScaleF(74.0f), rcOutCard_.Y + ScaleF(8.0f),
                                    std::max(ScaleF(80.0f), cardW - ScaleF(84.0f)), ScaleF(32.0f));
    rcMute_        = Gdiplus::RectF(rcVolCard_.X + cardW - ScaleF(94.0f), rcVolCard_.Y + ScaleF(10.0f),
                                    ScaleF(28.0f), ScaleF(24.0f));
    rcSliderTrack_ = Gdiplus::RectF(rcVolCard_.X + ScaleF(16.0f), rcVolCard_.Y + ScaleF(60.0f),
                                    std::max(ScaleF(40.0f), cardW - ScaleF(32.0f)), ScaleF(8.0f));
    rcSliderHit_   = Gdiplus::RectF(rcSliderTrack_.X - ScaleF(10.0f), rcSliderTrack_.Y - ScaleF(14.0f),
                                    rcSliderTrack_.Width + ScaleF(20.0f), ScaleF(36.0f));

    rcPower_  = Gdiplus::RectF(margin, ScaleF(374.0f), cardW, ScaleF(48.0f));
    rcFooter_ = Gdiplus::RectF(margin, ScaleF(430.0f), cardW, ScaleF(28.0f));
}

// ============ 绘制 ============
void MainWindow::DrawBackground(Gdiplus::Graphics* g, int w, int h) {
    Gdiplus::RectF full(0, 0, static_cast<float>(w), static_cast<float>(h));
    Gdiplus::LinearGradientBrush bg(
        Gdiplus::PointF(0, 0), Gdiplus::PointF(0, static_cast<float>(h)),
        C(255, 22, 24, 36), C(255, 14, 15, 24));
    g->FillRectangle(&bg, full);

    Gdiplus::GraphicsPath glowPath;
    glowPath.AddEllipse(-w * 0.2f, -h * 0.35f, w * 1.4f, h * 0.7f);
    Gdiplus::PathGradientBrush pgb(&glowPath);
    pgb.SetCenterColor(C(55, 118, 102, 255));
    Gdiplus::Color sc[1] = { C(0, 22, 24, 36) };
    int cnt = 1;
    pgb.SetSurroundColors(sc, &cnt);
    g->FillPath(&pgb, &glowPath);

    Gdiplus::GraphicsPath borderPath;
    float cornerR = dwmRounded_ ? ScaleF(8.0f) : ScaleF(14.0f);
    AddRoundRectPath(borderPath,
                     Gdiplus::RectF(0.5f, 0.5f, static_cast<float>(w) - 1.5f, static_cast<float>(h) - 1.5f),
                     cornerR);
    Gdiplus::Pen framePen(C(30, 255, 255, 255), 1.0f);
    g->DrawPath(&framePen, &borderPath);
}

void MainWindow::DrawHeader(Gdiplus::Graphics* g, int w) {
    (void)w;
    DrawTextBox(g, app::kAppTitle, fontTitle_,
                Gdiplus::RectF(ScaleF(20.0f), ScaleF(10.0f), ScaleF(90.0f), ScaleF(32.0f)),
                Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, C(255, 255, 255, 255));

    Gdiplus::Color dotClr = C(255, 142, 142, 154);
    Gdiplus::Color pillBg = C(30, 255, 255, 255);
    const wchar_t* stateStr = L"未连接";
    if (connState_ == app::ConnState::Connecting) {
        dotClr = C(255, 255, 159, 10);
        pillBg = C(36, 255, 159, 10);
        stateStr = L"连接中";
    } else if (connState_ == app::ConnState::Connected) {
        dotClr = (audioState_ == app::AudioState::Streaming)
            ? C(255, 52, 199, 89)
            : C(255, 100, 210, 255);
        pillBg = C(32, 52, 199, 89);
        stateStr = (audioState_ == app::AudioState::Streaming) ? L"播放中" : L"已接管";
    }

    Gdiplus::RectF rcPill(ScaleF(98.0f), ScaleF(15.0f), ScaleF(74.0f), ScaleF(22.0f));
    FillRoundRect(g, rcPill, ScaleF(11.0f), pillBg, C(40, 255, 255, 255), 1.0f);
    Gdiplus::SolidBrush dotBr(dotClr);
    float dotR = ScaleF(3.5f);
    g->FillEllipse(&dotBr, rcPill.X + ScaleF(9.0f), rcPill.Y + rcPill.Height * 0.5f - dotR,
                   dotR * 2.0f, dotR * 2.0f);
    DrawTextBox(g, stateStr, fontBadge_,
                Gdiplus::RectF(rcPill.X + ScaleF(18.0f), rcPill.Y, rcPill.Width - ScaleF(22.0f), rcPill.Height),
                Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, C(235, 255, 255, 255));

    auto drawSysBtn = [&](const Gdiplus::RectF& rc, bool closeBtn, HitArea id) {
        bool hover = (hoverArea_ == id);
        bool press = (pressedArea_ == id);
        Gdiplus::Color bg = press ? C(75, 255, 255, 255)
                                  : (hover ? (closeBtn ? C(180, 232, 65, 58) : C(45, 255, 255, 255))
                                           : C(22, 255, 255, 255));
        FillRoundRect(g, rc, ScaleF(8.0f), bg, C(25, 255, 255, 255), 1.0f);
        Gdiplus::Pen pen(C(220, 255, 255, 255), ScaleF(1.6f));
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        float cx = rc.X + rc.Width * 0.5f;
        float cy = rc.Y + rc.Height * 0.5f;
        float d = ScaleF(4.5f);
        if (!closeBtn) {
            g->DrawLine(&pen, cx - d, cy, cx + d, cy);
        } else {
            g->DrawLine(&pen, cx - d, cy - d, cx + d, cy + d);
            g->DrawLine(&pen, cx + d, cy - d, cx - d, cy + d);
        }
    };
    drawSysBtn(rcMin_, false, HitArea::MinBtn);
    drawSysBtn(rcClose_, true, HitArea::CloseBtn);
}

void MainWindow::DrawDeviceCard(Gdiplus::Graphics* g) {
    FillRoundRect(g, rcDevCard_, ScaleF(14.0f), C(255, 31, 34, 50), C(36, 255, 255, 255), 1.0f);

    DrawTextBox(g, L"手机蓝牙设备", fontCardTitle_,
                Gdiplus::RectF(rcDevCard_.X + ScaleF(14.0f), rcDevCard_.Y + ScaleF(10.0f),
                               ScaleF(140.0f), ScaleF(24.0f)),
                Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, C(190, 220, 225, 245));

    bool refHover = (hoverArea_ == HitArea::RefreshBtn);
    bool refPress = (pressedArea_ == HitArea::RefreshBtn);
    Gdiplus::Color refBg = scanning_ ? C(30, 124, 110, 255)
                                     : (refPress ? C(60, 255, 255, 255)
                                                 : (refHover ? C(45, 255, 255, 255) : C(22, 255, 255, 255)));
    FillRoundRect(g, rcRefresh_, ScaleF(12.0f), refBg, C(35, 255, 255, 255), 1.0f);
    DrawTextBox(g, scanning_ ? L"扫描中…" : L"↻ 刷新", fontBadge_, rcRefresh_,
                Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter, C(230, 255, 255, 255));

    if (hoverArea_ == HitArea::DeviceBox || pressedArea_ == HitArea::DeviceBox) {
        FillRoundRect(g, rcDeviceBox_, ScaleF(10.0f),
                      pressedArea_ == HitArea::DeviceBox ? C(30, 255, 255, 255) : C(18, 255, 255, 255),
                      C(0, 0, 0, 0));
    }

    float icoSz = ScaleF(38.0f);
    Gdiplus::RectF rcIco(rcDeviceBox_.X + ScaleF(6.0f),
                         rcDeviceBox_.Y + (rcDeviceBox_.Height - icoSz) * 0.5f,
                         icoSz, icoSz);
    bool hasDev = (selectedDevice_ >= 0 && selectedDevice_ < static_cast<int>(devices_.size()));
    bool radioOn = hasDev && (devices_[selectedDevice_].btRadioConnected ||
                              connState_ == app::ConnState::Connected);
    Gdiplus::Color icoBg = radioOn ? C(55, 52, 199, 89)
                                   : (hasDev ? C(55, 124, 110, 255) : C(30, 255, 255, 255));
    FillRoundRect(g, rcIco, icoSz * 0.5f, icoBg, C(50, 255, 255, 255), 1.0f);

    {
        float cx = rcIco.X + rcIco.Width * 0.5f;
        float cy = rcIco.Y + rcIco.Height * 0.5f;
        float r = ScaleF(7.5f);
        Gdiplus::Pen btPen(C(245, 255, 255, 255), ScaleF(1.6f));
        btPen.SetLineJoin(Gdiplus::LineJoinRound);
        btPen.SetStartCap(Gdiplus::LineCapRound);
        btPen.SetEndCap(Gdiplus::LineCapRound);
        Gdiplus::PointF pts[] = {
            { cx - r * 0.45f, cy - r * 0.45f },
            { cx + r * 0.50f, cy + r * 0.45f },
            { cx, cy + r },
            { cx, cy - r },
            { cx + r * 0.50f, cy - r * 0.45f },
            { cx - r * 0.45f, cy + r * 0.45f }
        };
        g->DrawLines(&btPen, pts, 6);
    }

    float textX = rcIco.X + rcIco.Width + ScaleF(12.0f);
    float textW = std::max(ScaleF(60.0f), rcDeviceBox_.X + rcDeviceBox_.Width - textX - ScaleF(4.0f));
    std::wstring devTitle = hasDev
        ? SimplifyDeviceName(devices_[selectedDevice_].name)
        : (scanning_ ? L"正在搜索已配对设备…" : L"未发现蓝牙音频设备");
    DrawTextBox(g, devTitle.c_str(), fontDevice_,
                Gdiplus::RectF(textX, rcDeviceBox_.Y + ScaleF(8.0f), textW, ScaleF(24.0f)),
                Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter,
                hasDev ? C(255, 255, 255, 255) : C(150, 255, 255, 255));

    std::wstring subLine;
    Gdiplus::Color subColor = C(165, 200, 208, 230);
    if (hasDev) {
        const auto& d = devices_[selectedDevice_];
        if (d.btRadioConnected || connState_ == app::ConnState::Connected) {
            subLine = (connState_ == app::ConnState::Connected)
                ? L"A2DP 音频已激活 · 正在转发至电脑输出"
                : L"蓝牙无线已连接 · 点击可切换设备";
            subColor = C(220, 96, 224, 130);
        } else {
            subLine = L"当前未在手机端连接 · " + (d.btAddr.empty() ? L"请先蓝牙配对" : d.btAddr);
        }
    } else {
        subLine = L"请先在 Windows 蓝牙设置配对手机后点刷新";
    }
    DrawTextBox(g, subLine.c_str(), fontSub_,
                Gdiplus::RectF(textX, rcDeviceBox_.Y + ScaleF(33.0f), textW, ScaleF(20.0f)),
                Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, subColor);

    if (devices_.size() > 1) {
        auto drawArrow = [&](const Gdiplus::RectF& rc, bool left, HitArea id) {
            bool h = (hoverArea_ == id);
            FillRoundRect(g, rc, ScaleF(8.0f), h ? C(50, 255, 255, 255) : C(22, 255, 255, 255),
                          C(30, 255, 255, 255), 1.0f);
            Gdiplus::Pen pen(C(235, 255, 255, 255), ScaleF(1.7f));
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            float cx = rc.X + rc.Width * 0.5f;
            float cy = rc.Y + rc.Height * 0.5f;
            float dx = ScaleF(3.0f) * (left ? 1.0f : -1.0f);
            float dy = ScaleF(4.2f);
            Gdiplus::PointF pts[3] = {
                { cx + dx, cy - dy },
                { cx - dx, cy },
                { cx + dx, cy + dy }
            };
            g->DrawLines(&pen, pts, 3);
        };
        drawArrow(rcPrev_, true, HitArea::PrevBtn);
        drawArrow(rcNext_, false, HitArea::NextBtn);
    }
}

void MainWindow::DrawOutputCard(Gdiplus::Graphics* g) {
    FillRoundRect(g, rcOutCard_, ScaleF(12.0f), C(255, 31, 34, 50), C(36, 255, 255, 255), 1.0f);

    DrawTextBox(g, L"输出至", fontCardTitle_,
                Gdiplus::RectF(rcOutCard_.X + ScaleF(14.0f), rcOutCard_.Y + ScaleF(4.0f),
                               ScaleF(60.0f), rcOutCard_.Height - ScaleF(8.0f)),
                Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, C(190, 220, 225, 245));

    bool hover = (hoverArea_ == HitArea::OutputBox);
    bool press = (pressedArea_ == HitArea::OutputBox);
    Gdiplus::Color boxBg = press ? C(45, 255, 255, 255) : (hover ? C(30, 255, 255, 255) : C(18, 255, 255, 255));
    FillRoundRect(g, rcOutBox_, ScaleF(8.0f), boxBg, C(28, 255, 255, 255), 1.0f);

    std::wstring label = selectedRenderName_.empty() ? L"跟随系统默认输出" : selectedRenderName_;
    DrawTextBox(g, label.c_str(), fontSub_,
                Gdiplus::RectF(rcOutBox_.X + ScaleF(10.0f), rcOutBox_.Y,
                               std::max(ScaleF(40.0f), rcOutBox_.Width - ScaleF(30.0f)), rcOutBox_.Height),
                Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, C(235, 235, 240, 255));

    // 右侧下拉小三角
    Gdiplus::Pen arrowPen(C(190, 220, 225, 245), ScaleF(1.5f));
    arrowPen.SetStartCap(Gdiplus::LineCapRound);
    arrowPen.SetEndCap(Gdiplus::LineCapRound);
    float ax = rcOutBox_.X + rcOutBox_.Width - ScaleF(15.0f);
    float ay = rcOutBox_.Y + rcOutBox_.Height * 0.5f + ScaleF(1.5f);
    Gdiplus::PointF pts[3] = {
        { ax - ScaleF(3.5f), ay - ScaleF(2.5f) },
        { ax,                ay + ScaleF(1.5f) },
        { ax + ScaleF(3.5f), ay - ScaleF(2.5f) }
    };
    g->DrawLines(&arrowPen, pts, 3);
}

void MainWindow::DrawVolumeCard(Gdiplus::Graphics* g) {
    FillRoundRect(g, rcVolCard_, ScaleF(14.0f), C(255, 31, 34, 50), C(36, 255, 255, 255), 1.0f);

    DrawTextBox(g, L"手机音量", fontCardTitle_,
                Gdiplus::RectF(rcVolCard_.X + ScaleF(14.0f), rcVolCard_.Y + ScaleF(10.0f),
                               ScaleF(70.0f), ScaleF(24.0f)),
                Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, C(190, 220, 225, 245));

    Gdiplus::RectF rcTag(rcVolCard_.X + ScaleF(78.0f), rcVolCard_.Y + ScaleF(13.0f),
                         ScaleF(134.0f), ScaleF(18.0f));
    FillRoundRect(g, rcTag, ScaleF(9.0f), C(40, 124, 110, 255), C(55, 124, 110, 255), 1.0f);
    DrawTextBox(g, L"独立调节 · 不动电脑音量", fontBadge_, rcTag,
                Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter, C(230, 185, 178, 255));

    bool muteHover = (hoverArea_ == HitArea::MuteBtn);
    Gdiplus::Color muteBg = muted_ ? C(85, 255, 69, 58)
                                   : (muteHover ? C(45, 255, 255, 255) : C(22, 255, 255, 255));
    FillRoundRect(g, rcMute_, ScaleF(8.0f), muteBg, C(35, 255, 255, 255), 1.0f);
    {
        float cx = rcMute_.X + rcMute_.Width * 0.5f;
        float cy = rcMute_.Y + rcMute_.Height * 0.5f;
        Gdiplus::SolidBrush spkBr(C(245, 255, 255, 255));
        Gdiplus::PointF body[] = {
            { cx - ScaleF(5.5f), cy - ScaleF(2.5f) },
            { cx - ScaleF(2.5f), cy - ScaleF(2.5f) },
            { cx + ScaleF(1.0f), cy - ScaleF(5.5f) },
            { cx + ScaleF(1.0f), cy + ScaleF(5.5f) },
            { cx - ScaleF(2.5f), cy + ScaleF(2.5f) },
            { cx - ScaleF(5.5f), cy + ScaleF(2.5f) }
        };
        g->FillPolygon(&spkBr, body, 6);
        Gdiplus::Pen wavePen(muted_ ? C(255, 255, 120, 110) : C(235, 255, 255, 255), ScaleF(1.6f));
        wavePen.SetStartCap(Gdiplus::LineCapRound);
        wavePen.SetEndCap(Gdiplus::LineCapRound);
        if (muted_) {
            g->DrawLine(&wavePen, cx + ScaleF(3.0f), cy - ScaleF(3.0f), cx + ScaleF(7.0f), cy + ScaleF(3.0f));
            g->DrawLine(&wavePen, cx + ScaleF(7.0f), cy - ScaleF(3.0f), cx + ScaleF(3.0f), cy + ScaleF(3.0f));
        } else {
            g->DrawArc(&wavePen, cx - ScaleF(1.0f), cy - ScaleF(4.0f), ScaleF(6.0f), ScaleF(8.0f), -50.0f, 100.0f);
        }
    }

    wchar_t pctBuf[16];
    if (muted_) wcscpy_s(pctBuf, L"静音");
    else swprintf(pctBuf, 16, L"%d%%", static_cast<int>(volume_ * 100.0f + 0.5f));
    DrawTextBox(g, pctBuf, fontPercent_,
                Gdiplus::RectF(rcMute_.X + rcMute_.Width + ScaleF(4.0f), rcVolCard_.Y + ScaleF(10.0f),
                               ScaleF(52.0f), ScaleF(24.0f)),
                Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter,
                muted_ ? C(255, 255, 110, 100) : C(255, 162, 150, 255));

    float trackR = rcSliderTrack_.Height * 0.5f;
    FillRoundRect(g, rcSliderTrack_, trackR, C(40, 255, 255, 255), C(25, 255, 255, 255), 1.0f);

    float ratio = muted_ ? 0.0f : volume_;
    float fillW = rcSliderTrack_.Width * ratio;
    if (fillW > 2.0f) {
        Gdiplus::RectF rcFill(rcSliderTrack_.X, rcSliderTrack_.Y, fillW, rcSliderTrack_.Height);
        FillRoundRect(g, rcFill, trackR,
                      muted_ ? C(160, 160, 160, 175) : C(255, 124, 110, 255),
                      C(0, 0, 0, 0), 0.0f);
    }

    float thumbX = rcSliderTrack_.X + rcSliderTrack_.Width * volume_;
    float thumbY = rcSliderTrack_.Y + rcSliderTrack_.Height * 0.5f;
    float thumbR = (hoverArea_ == HitArea::VolumeSlider || draggingVolume_) ? ScaleF(10.0f) : ScaleF(8.5f);
    Gdiplus::SolidBrush shadowBr(C(70, 0, 0, 0));
    g->FillEllipse(&shadowBr, thumbX - thumbR, thumbY - thumbR + ScaleF(1.5f), thumbR * 2.0f, thumbR * 2.0f);
    Gdiplus::SolidBrush thumbBr(C(255, 255, 255, 255));
    g->FillEllipse(&thumbBr, thumbX - thumbR, thumbY - thumbR, thumbR * 2.0f, thumbR * 2.0f);
    Gdiplus::Pen thumbRing(muted_ ? C(190, 255, 90, 80) : C(220, 124, 110, 255), ScaleF(2.0f));
    g->DrawEllipse(&thumbRing, thumbX - thumbR, thumbY - thumbR, thumbR * 2.0f, thumbR * 2.0f);

    const wchar_t* sessionTxt = L"连接蓝牙后直接转发手机音频到电脑";
    Gdiplus::Color sessionClr = C(155, 200, 208, 230);
    if (connState_ == app::ConnState::Connected) {
        if (audioState_ == app::AudioState::Error) {
            sessionTxt = L"音频通道初始化失败，请检查输出设备";
            sessionClr = C(240, 255, 110, 100);
        } else if (sessionBound_ && audioState_ == app::AudioState::Streaming) {
            sessionTxt = L"手机音频直连转发中 · 独立控制音量";
            sessionClr = C(235, 98, 224, 134);
        } else if (sessionBound_) {
            sessionTxt = L"音频通道已就绪 · 等待手机播放";
            sessionClr = C(220, 120, 210, 255);
        } else {
            sessionTxt = L"A2DP 已连接 · 正在建立音频转发通道…";
            sessionClr = C(225, 255, 195, 90);
        }
    }
    DrawTextBox(g, sessionTxt, fontSub_,
                Gdiplus::RectF(rcVolCard_.X + ScaleF(14.0f), rcVolCard_.Y + ScaleF(88.0f),
                               rcVolCard_.Width - ScaleF(88.0f), ScaleF(22.0f)),
                Gdiplus::StringAlignmentNear, Gdiplus::StringAlignmentCenter, sessionClr);

    if (connState_ == app::ConnState::Connected) {
        Gdiplus::RectF rcMeter(rcVolCard_.X + rcVolCard_.Width - ScaleF(66.0f),
                               rcVolCard_.Y + ScaleF(96.0f), ScaleF(50.0f), ScaleF(6.0f));
        FillRoundRect(g, rcMeter, ScaleF(3.0f), C(35, 255, 255, 255), C(0, 0, 0, 0), 0.0f);
        float level = std::min(1.0f, std::max(0.0f, audioPeak_));
        if (level > 0.01f && !muted_) {
            Gdiplus::RectF rcLvl(rcMeter.X, rcMeter.Y, rcMeter.Width * level, rcMeter.Height);
            FillRoundRect(g, rcLvl, ScaleF(3.0f), C(255, 52, 199, 89), C(0, 0, 0, 0), 0.0f);
        }
    }
}

void MainWindow::DrawPowerButton(Gdiplus::Graphics* g) {
    bool hasDev = (selectedDevice_ >= 0 && selectedDevice_ < static_cast<int>(devices_.size()));
    bool enabled = (connState_ != app::ConnState::Disconnected) || (hasDev && !scanning_);
    bool hover = (hoverArea_ == HitArea::PowerBtn) && enabled;
    bool press = (pressedArea_ == HitArea::PowerBtn) && enabled;

    Gdiplus::Color topClr, botClr;
    const wchar_t* label = L"开始播放手机音频";

    if (connState_ == app::ConnState::Connected) {
        label = L"断开手机音频";
        topClr = press ? C(255, 195, 45, 38) : (hover ? C(255, 255, 92, 82) : C(255, 238, 68, 58));
        botClr = press ? C(255, 175, 38, 32) : (hover ? C(255, 230, 62, 54) : C(255, 212, 48, 42));
    } else if (connState_ == app::ConnState::Connecting) {
        label = L"连接中…（点击取消）";
        topClr = hover ? C(255, 255, 172, 40) : C(255, 235, 148, 12);
        botClr = hover ? C(255, 232, 145, 15) : C(255, 206, 124, 6);
    } else if (!enabled) {
        topClr = C(90, 100, 102, 130);
        botClr = C(90, 82, 84, 110);
    } else {
        topClr = press ? C(255, 92, 80, 215) : (hover ? C(255, 138, 125, 255) : C(255, 120, 106, 255));
        botClr = press ? C(255, 78, 66, 195) : (hover ? C(255, 110, 96, 240) : C(255, 94, 82, 232));
    }

    Gdiplus::RectF rc = rcPower_;
    if (press) rc.Y += ScaleF(1.0f);

    Gdiplus::GraphicsPath path;
    AddRoundRectPath(path, rc, ScaleF(14.0f));
    Gdiplus::LinearGradientBrush br(
        Gdiplus::PointF(rc.X, rc.Y),
        Gdiplus::PointF(rc.X, rc.Y + rc.Height),
        topClr, botClr);
    g->FillPath(&br, &path);

    Gdiplus::Pen border(C(enabled ? 75 : 30, 255, 255, 255), 1.0f);
    g->DrawPath(&border, &path);

    DrawTextBox(g, label, fontBtn_, rc,
                Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter,
                enabled ? C(255, 255, 255, 255) : C(150, 255, 255, 255));
}

void MainWindow::DrawFooter(Gdiplus::Graphics* g) {
    const wchar_t* msg = statusDetail_.empty()
        ? L"WASAPI 直采转发 · 滚轮快速调手机音量"
        : statusDetail_.c_str();
    DrawTextBox(g, msg, fontSub_, rcFooter_,
                Gdiplus::StringAlignmentCenter, Gdiplus::StringAlignmentCenter,
                C(160, 195, 205, 228));
}

void MainWindow::OnPaint(HDC hdc) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int W = std::max(1L, rc.right);
    int H = std::max(1L, rc.bottom);

    if (!backBmp_ || backBmpW_ != W || backBmpH_ != H) {
        DisposeBackBuffer();
        backBmp_ = new Gdiplus::Bitmap(W, H, PixelFormat32bppPARGB);
        backBmpW_ = W;
        backBmpH_ = H;
    }

    if (backBmp_) {
        Gdiplus::Graphics g(backBmp_);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);

        DrawBackground(&g, W, H);
        DrawHeader(&g, W);
        DrawDeviceCard(&g);
        DrawOutputCard(&g);
        DrawVolumeCard(&g);
        DrawPowerButton(&g);
        DrawFooter(&g);

        Gdiplus::Graphics screen(hdc);
        screen.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
        screen.DrawImage(backBmp_, 0, 0);
    }
}

// ============ 交互逻辑 ============
MainWindow::HitArea MainWindow::HitTest(int x, int y) const {
    if (PtInRectF(rcMin_, x, y))       return HitArea::MinBtn;
    if (PtInRectF(rcClose_, x, y))     return HitArea::CloseBtn;
    if (PtInRectF(rcRefresh_, x, y))   return HitArea::RefreshBtn;
    if (devices_.size() > 1) {
        if (PtInRectF(rcPrev_, x, y))  return HitArea::PrevBtn;
        if (PtInRectF(rcNext_, x, y))  return HitArea::NextBtn;
    }
    if (PtInRectF(rcDeviceBox_, x, y)) return HitArea::DeviceBox;
    if (PtInRectF(rcOutBox_, x, y))    return HitArea::OutputBox;
    if (PtInRectF(rcMute_, x, y))      return HitArea::MuteBtn;
    if (PtInRectF(rcSliderHit_, x, y)) return HitArea::VolumeSlider;
    if (PtInRectF(rcPower_, x, y))     return HitArea::PowerBtn;
    return HitArea::None;
}

LRESULT MainWindow::OnNcHitTest(int x, int y) {
    return HitTest(x, y) == HitArea::None ? HTCAPTION : HTCLIENT;
}

void MainWindow::OnMouseMove(int x, int y) {
    if (draggingVolume_) {
        UpdateVolumeFromX(x);
    }
    if (!mouseTracked_) {
        TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd_, 0 };
        TrackMouseEvent(&tme);
        mouseTracked_ = true;
    }
    HitArea now = HitTest(x, y);
    if (now != hoverArea_) {
        hoverArea_ = now;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::OnMouseLeave() {
    mouseTracked_ = false;
    if (hoverArea_ != HitArea::None) {
        hoverArea_ = HitArea::None;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::OnLButtonDown(int x, int y) {
    HitArea area = HitTest(x, y);
    pressedArea_ = area;
    if (area == HitArea::VolumeSlider) {
        draggingVolume_ = true;
        SetCapture(hwnd_);
        UpdateVolumeFromX(x);
        return;
    }
    if (area != HitArea::None) {
        SetCapture(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::OnLButtonUp(int x, int y) {
    if (draggingVolume_) {
        draggingVolume_ = false;
        if (GetCapture() == hwnd_) ReleaseCapture();
        pressedArea_ = HitArea::None;
        RegSetFloat(L"LastVolume", volume_);
        UpdateTrayTip();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    HitArea action = pressedArea_;
    pressedArea_ = HitArea::None;
    if (GetCapture() == hwnd_) ReleaseCapture();

    if (action != HitTest(x, y)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    switch (action) {
    case HitArea::MinBtn:     ShowWindow(hwnd_, SW_MINIMIZE); break;
    case HitArea::CloseBtn:   HideToTray(); break;
    case HitArea::RefreshBtn: StartAsyncScan(); break;
    case HitArea::PrevBtn:
        if (!devices_.empty() && connState_ == app::ConnState::Disconnected &&
            !btAudio_.IsConnecting() && !btAudio_.IsConnected()) {
            int n = static_cast<int>(devices_.size());
            SelectDeviceByIndex((selectedDevice_ - 1 + n) % n);
        }
        break;
    case HitArea::NextBtn:
        if (!devices_.empty() && connState_ == app::ConnState::Disconnected &&
            !btAudio_.IsConnecting() && !btAudio_.IsConnected()) {
            int n = static_cast<int>(devices_.size());
            SelectDeviceByIndex((selectedDevice_ + 1) % n);
        }
        break;
    case HitArea::DeviceBox:  ShowDevicePopupMenu(); break;
    case HitArea::OutputBox:  ShowOutputPopupMenu(); break;
    case HitArea::MuteBtn:    OnToggleMute(); break;
    case HitArea::PowerBtn:   OnStartOrCancel(); break;
    default: break;
    }
    if (IsWindow(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::OnCaptureChanged() {
    if (draggingVolume_ || pressedArea_ != HitArea::None) {
        draggingVolume_ = false;
        pressedArea_ = HitArea::None;
        RegSetFloat(L"LastVolume", volume_);
        UpdateTrayTip();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::OnMouseWheel(short delta) {
    float step = (delta > 0 ? 0.05f : -0.05f);
    if (delta > 0 && muted_) {
        muted_ = false;
        btVolume_.SetMuted(false);
        RegSetStr(L"LastMuted", L"0");
    }
    ApplyVolume(volume_ + step);
    RegSetFloat(L"LastVolume", volume_);
    UpdateTrayTip();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::UpdateVolumeFromX(int x) {
    if (rcSliderTrack_.Width <= 1.0f) return;
    float ratio = (static_cast<float>(x) - rcSliderTrack_.X) / rcSliderTrack_.Width;
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    if (muted_ && ratio > 0.01f) {
        muted_ = false;
        btVolume_.SetMuted(false);
        RegSetStr(L"LastMuted", L"0");
    }
    ApplyVolume(ratio);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::ApplyVolume(float ratio) {
    if (ratio < 0.0f) ratio = 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    volume_ = ratio;
    btVolume_.SetVolume(volume_);
}

void MainWindow::OnToggleMute() {
    muted_ = !muted_;
    btVolume_.SetMuted(muted_);
    RegSetStr(L"LastMuted", muted_ ? L"1" : L"0");
    UpdateTrayTip();
}

// ============ 生命周期 ============
void MainWindow::OnCreate() {
    lastDeviceId_ = RegGetStr(L"LastDeviceId");
    selectedRenderId_ = RegGetStr(L"LastRenderId");
    float v = RegGetFloat(L"LastVolume", 0.85f);
    if (v < 0.0f || v > 1.0f) v = 0.85f;
    volume_ = v;
    muted_ = (RegGetStr(L"LastMuted") == L"1");
    RefreshOutputLabel();

    int winDpi = static_cast<int>(GetDpiForWindow(hwnd_));
    if (winDpi > 0 && winDpi != dpi_) {
        dpi_ = winDpi;
        LoadAppIcons();
        RecreateFonts();
        HMONITOR hMon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        int winW = Scale(app::kWindowWidth);
        int winH = Scale(app::kWindowHeight);
        if (GetMonitorInfoW(hMon, &mi)) {
            int x = mi.rcWork.left + (mi.rcWork.right - mi.rcWork.left - winW) / 2;
            int y = mi.rcWork.top + (mi.rcWork.bottom - mi.rcWork.top - winH) / 2;
            SetWindowPos(hwnd_, nullptr, x, y, winW, winH, SWP_NOZORDER | SWP_NOACTIVATE);
        } else {
            SetWindowPos(hwnd_, nullptr, 0, 0, winW, winH, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    ConfigureDwmWindow();
    OnSize();

    btAudio_.SetStateCallback([this](app::ConnState st, const std::wstring& detail) {
        if (!hwnd_) return;
        wchar_t* copy = nullptr;
        if (!detail.empty()) {
            copy = new wchar_t[detail.size() + 1];
            wcscpy_s(copy, detail.size() + 1, detail.c_str());
        }
        if (!PostMessageW(hwnd_, app::WM_APP_BT_STATE, static_cast<WPARAM>(st),
                          reinterpret_cast<LPARAM>(copy))) {
            delete[] copy;
        }
    });

    btVolume_.SetStatusCallback([this](app::AudioState st, bool bound, float peak) {
        if (!hwnd_) return;
        uint32_t peakInt = static_cast<uint32_t>(std::min(1.0f, std::max(0.0f, peak)) * 1000.0f);
        uint32_t packed = ((bound ? 1U : 0U) << 16) | (peakInt & 0xFFFFU);
        PostMessageW(hwnd_, app::WM_APP_AUDIO_STATUS, static_cast<WPARAM>(st),
                     static_cast<LPARAM>(packed));
    });

    AddTrayIcon();
    StartAsyncScan();
}

void MainWindow::OnDestroy() {
    reallyClosing_ = true;
    RemoveTrayIcon();
    DisposeBackBuffer();

    // 先等待工作线程彻底停止并 join，再清空回调，避免线程竞态崩溃
    btAudio_.Disconnect();
    btVolume_.Stop();
    if (scanTh_.joinable()) scanTh_.join();

    btAudio_.SetStateCallback(nullptr);
    btVolume_.SetStatusCallback(nullptr);

    MSG msg{};
    while (PeekMessageW(&msg, hwnd_, app::WM_APP_BT_STATE, app::WM_APP_DEVICES_DONE, PM_REMOVE)) {
        if (msg.message == app::WM_APP_BT_STATE) {
            delete[] reinterpret_cast<wchar_t*>(msg.lParam);
        } else if (msg.message == app::WM_APP_DEVICES_DONE) {
            delete reinterpret_cast<bt_audio::ScanResult*>(msg.lParam);
        }
    }
}

// ============ 设备扫描与连接控制 ============
void MainWindow::StartAsyncScan() {
    if (scanning_ || connState_ != app::ConnState::Disconnected ||
        btAudio_.IsConnecting() || btAudio_.IsConnected()) {
        return;
    }
    scanning_ = true;
    uint32_t seq = ++scanSeq_;
    if (scanTh_.joinable()) scanTh_.join();

    InvalidateRect(hwnd_, nullptr, FALSE);
    scanTh_ = std::thread([this, seq]() {
        auto* res = new bt_audio::ScanResult();
        res->devices = bt_audio::BtAudioConnection::EnumerateDevices();
        res->ok = true;
        if (!hwnd_ || !PostMessageW(hwnd_, app::WM_APP_DEVICES_DONE,
                                   static_cast<WPARAM>(seq), reinterpret_cast<LPARAM>(res))) {
            delete res;
            scanning_ = false;
        }
    });
}

void MainWindow::OnDevicesScanned(WPARAM seq, bt_audio::ScanResult* res) {
    if (seq != scanSeq_.load() || !res) return;
    scanning_ = false;

    std::wstring prevSelectedId;
    if (selectedDevice_ >= 0 && selectedDevice_ < static_cast<int>(devices_.size())) {
        prevSelectedId = devices_[selectedDevice_].id;
    } else {
        prevSelectedId = lastDeviceId_;
    }

    devices_ = std::move(res->devices);
    selectedDevice_ = -1;

    if (!prevSelectedId.empty()) {
        for (int i = 0; i < static_cast<int>(devices_.size()); ++i) {
            if (devices_[i].id == prevSelectedId) {
                selectedDevice_ = i;
                break;
            }
        }
    }
    if (selectedDevice_ < 0 && !devices_.empty()) {
        selectedDevice_ = 0;
    }

    if (devices_.empty()) {
        statusDetail_ = L"未找到可接收音频的蓝牙设备，请先在系统蓝牙配对手机";
    } else if (selectedDevice_ >= 0 && !devices_[selectedDevice_].btRadioConnected) {
        statusDetail_ = L"提示：手机尚未开启蓝牙连接，连接后点击下方按钮即可播放";
    } else {
        statusDetail_.clear();
    }

    RefreshOutputLabel();
    OnSize();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::SelectDeviceByIndex(int idx) {
    if (idx < 0 || idx >= static_cast<int>(devices_.size())) return;
    selectedDevice_ = idx;
    lastDeviceId_ = devices_[idx].id;
    RegSetStr(L"LastDeviceId", lastDeviceId_);
    if (devices_[idx].btRadioConnected) statusDetail_.clear();
    else statusDetail_ = L"提示：该设备当前未在手机端蓝牙连接";
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::ShowDevicePopupMenu() {
    if (menuOpen_) return;
    if (connState_ != app::ConnState::Disconnected ||
        btAudio_.IsConnecting() || btAudio_.IsConnected()) {
        statusDetail_ = L"请先断开当前音频连接再切换设备";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (devices_.empty()) {
        StartAsyncScan();
        return;
    }

    menuOpen_ = true;
    HMENU hMenu = CreatePopupMenu();
    for (int i = 0; i < static_cast<int>(devices_.size()); ++i) {
        std::wstring item = SimplifyDeviceName(devices_[i].name);
        if (devices_[i].btRadioConnected) item += L"  [蓝牙已连接]";
        else item += L"  [未连接]";
        UINT flags = MF_STRING | (i == selectedDevice_ ? MF_CHECKED : 0);
        AppendMenuW(hMenu, flags, static_cast<UINT_PTR>(100 + i), item.c_str());
    }
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 99, L"↻ 重新扫描蓝牙设备");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(hMenu);
    menuOpen_ = false;

    if (!IsWindow(hwnd_)) return;
    if (cmd == 99) StartAsyncScan();
    else if (cmd >= 100 && cmd < 100 + static_cast<int>(devices_.size())) {
        SelectDeviceByIndex(cmd - 100);
    }
}

void MainWindow::RefreshOutputLabel() {
    auto list = audio::BtVolumeControl::EnumerateRenderDevices();
    std::wstring defaultLabel = L"跟随系统默认输出";
    bool foundSelected = false;
    for (const auto& d : list) {
        if (d.id.empty()) {
            defaultLabel = d.name;
            continue;
        }
        if (!selectedRenderId_.empty() && d.id == selectedRenderId_) {
            selectedRenderName_ = d.name;
            foundSelected = true;
            break;
        }
    }
    if (!foundSelected) {
        if (!selectedRenderId_.empty()) {
            selectedRenderId_.clear();
            RegSetStr(L"LastRenderId", L"");
        }
        selectedRenderName_ = defaultLabel;
    }
}

void MainWindow::ShowOutputPopupMenu() {
    if (menuOpen_) return;
    menuOpen_ = true;

    HMENU menu = CreatePopupMenu();
    if (!menu) {
        menuOpen_ = false;
        return;
    }

    auto list = audio::BtVolumeControl::EnumerateRenderDevices();
    if (list.empty()) {
        list.push_back({ L"", L"跟随系统默认输出" });
    }

    for (size_t i = 0; i < list.size() && i < 60; ++i) {
        bool checked = (i == 0) ? selectedRenderId_.empty() : (list[i].id == selectedRenderId_);
        UINT flags = MF_STRING | (checked ? MF_CHECKED : 0);
        AppendMenuW(menu, flags, 200 + static_cast<UINT>(i), list[i].name.c_str());
        if (i == 0 && list.size() > 1) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        }
    }

    POINT pt{ static_cast<LONG>(rcOutBox_.X), static_cast<LONG>(rcOutBox_.GetBottom()) + Scale(4) };
    ClientToScreen(hwnd_, &pt);
    SetForegroundWindow(hwnd_);
    UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN,
                              pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    menuOpen_ = false;

    if (!IsWindow(hwnd_) || cmd == 0) return;
    if (cmd >= 200) {
        size_t idx = static_cast<size_t>(cmd - 200);
        if (idx < list.size()) {
            selectedRenderId_ = list[idx].id;
        }
    }
    RegSetStr(L"LastRenderId", selectedRenderId_);
    RefreshOutputLabel();
    btVolume_.SetTargetRenderDevice(selectedRenderId_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::OnStartOrCancel() {
    if (btAudio_.IsConnected() || btAudio_.IsConnecting() ||
        connState_ == app::ConnState::Connected || connState_ == app::ConnState::Connecting) {
        OnStop();
        return;
    }
    if (scanning_ || selectedDevice_ < 0 || selectedDevice_ >= static_cast<int>(devices_.size())) {
        return;
    }

    const auto& dev = devices_[selectedDevice_];
    connState_ = app::ConnState::Connecting;
    statusDetail_ = L"正在请求手机建立 A2DP 音频流…";
    UpdateTrayTip();
    InvalidateRect(hwnd_, nullptr, FALSE);
    btAudio_.Connect(dev.id);
}

void MainWindow::OnStop() {
    btVolume_.Stop();
    btAudio_.Disconnect();

    // 清除停止前残留于消息队列中的状态/音频消息
    MSG msg{};
    while (PeekMessageW(&msg, hwnd_, app::WM_APP_BT_STATE, app::WM_APP_AUDIO_STATUS, PM_REMOVE)) {
        if (msg.message == app::WM_APP_BT_STATE) {
            delete[] reinterpret_cast<wchar_t*>(msg.lParam);
        }
    }

    connState_ = app::ConnState::Disconnected;
    audioState_ = app::AudioState::Idle;
    sessionBound_ = false;
    audioPeak_ = 0.0f;
    statusDetail_ = L"已断开手机音频连接";
    UpdateTrayTip();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ============ 设备名简化 ============
std::wstring MainWindow::SimplifyDeviceName(const std::wstring& raw) {
    if (raw.empty()) return raw;
    std::wstring s = raw;

    auto stripParen = [&](wchar_t open, wchar_t close) {
        size_t p;
        while ((p = s.find(open)) != std::wstring::npos) {
            size_t c = s.find(close, p);
            if (c != std::wstring::npos) s.erase(p, c - p + 1);
            else { s.erase(p); break; }
        }
    };
    stripParen(L'(', L')');
    stripParen(L'（', L'）');

    static const wchar_t* kSuffix[] = {
        L" bluetooth audio", L" bluetooth", L"-audio", L" audio",
        L" a2dp", L" snk", L" le", L" audio sink", L" sink",
        L" 蓝牙音频", L" 蓝牙", nullptr
    };
    bool again = true;
    while (again) {
        again = false;
        std::wstring low = s;
        for (auto& c : low) c = towlower(c);
        for (int i = 0; kSuffix[i]; ++i) {
            std::wstring suf = kSuffix[i];
            if (low.size() >= suf.size() &&
                low.compare(low.size() - suf.size(), suf.size(), suf) == 0) {
                s = s.substr(0, s.size() - suf.size());
                again = true;
                break;
            }
        }
    }

    std::wstring out;
    bool space = false;
    for (wchar_t c : s) {
        if (c == L' ' || c == L'\t') {
            if (!out.empty() && !space) { out += L' '; space = true; }
        } else {
            out += c;
            space = false;
        }
    }
    while (!out.empty() && (out.front() == L' ' || out.front() == L'\t')) out.erase(out.begin());
    while (!out.empty() && (out.back() == L' ' || out.back() == L'\t')) out.pop_back();
    return out.empty() ? raw : out;
}

} // namespace win

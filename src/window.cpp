// window.cpp - 主窗口实现（圆形 Apple 风格毛玻璃 / GDI+ / 不吵队友）
#include "window.h"
#include "resource.h"   // 内嵌图标 IDI_APP
#include <shellscalingapi.h>
#include <windowsx.h>
#include <cmath>
#include <algorithm>
#include <cwchar>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "gdiplus.lib")

// ============ 设置持久化（注册表，单文件自包含，无外部文件）============
namespace {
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
        if (RegQueryValueExW(hk, name, nullptr, &type, nullptr, &size) == ERROR_SUCCESS
                && type == REG_SZ && size > 0) {
            out.resize(size / sizeof(wchar_t));
            RegQueryValueExW(hk, name, nullptr, &type,
                reinterpret_cast<BYTE*>(out.data()), &size);
            if (!out.empty() && out.back() == L'\0') out.pop_back();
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
    return static_cast<float>(wcstof(s.c_str(), nullptr));
}
}

namespace win {

static MainWindow* g_main = nullptr;
static UINT s_wmTaskbarCreated = 0;

static constexpr float PI = 3.14159265358979f;

// ============ 工具 ============
// 数学角度 -> GDI+ 角度（0°=右，正 sweep=顺时针）
static float MathToGdiDeg(float mathDeg) {
    float d = 360.0f - mathDeg;
    while (d < 0) d += 360.0f;
    while (d >= 360.0f) d -= 360.0f;
    return d;
}

// 屏幕坐标 -> 数学角度（0°=右，90°=上，CCW 正）
static float PointToMathAngle(float cx, float cy, float x, float y) {
    float dx = x - cx;
    float dy = cy - y; // 屏幕 y 向下，数学 y 向上
    float rad = std::atan2(dy, dx);
    if (rad < 0) rad += 2.0f * PI;
    return rad * 180.0f / PI;
}

static Gdiplus::Color C(BYTE a, BYTE r, BYTE g, BYTE b) {
    return Gdiplus::Color(a, r, g, b);
}

namespace clr {
    constexpr BYTE glassFill        = 35;
    constexpr BYTE glassFillHover   = 55;
    constexpr BYTE glassBorder      = 70;
    constexpr BYTE glassBorderHover = 110;
    constexpr BYTE glassShadow      = 35;

    inline Gdiplus::Color White()       { return C(255, 255, 255, 255); }
    inline Gdiplus::Color TextSec()     { return C(180, 255, 255, 255); }
    inline Gdiplus::Color Primary()     { return C(255, 124, 110, 255); }
    inline Gdiplus::Color PrimaryLight(){ return C(255, 150, 138, 255); }
    inline Gdiplus::Color Connected()   { return C(255, 52, 199, 89); }
    inline Gdiplus::Color Connecting()  { return C(255, 255, 149, 0); }
    inline Gdiplus::Color Disconnected(){ return C(255, 255, 69, 58); }
}

// ============ 生命周期 ============
MainWindow::MainWindow() {
    g_main = this;
    s_wmTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
}

MainWindow::~MainWindow() {
    DisposeAssets();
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
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr; // DWM 玻璃 + GDI+ 自绘
    wc.lpszClassName = app::kAppClass;
    dpi_ = static_cast<int>(GetDpiForSystem());
    RecreateFonts();
    hIconApp_ = CreateAppIcon();
    wc.hIcon = hIconApp_;       // 内嵌 IDI_APP（含多分辨率）
    wc.hIconSm = hIconApp_;
    RegisterClassExW(&wc);

    // 无边框圆形窗口：不要 WS_CAPTION / WS_SYSMENU / 标题栏
    DWORD style = WS_POPUP;
    DWORD exStyle = WS_EX_APPWINDOW;

    int clientW = Scale(app::kWindowWidth);
    int clientH = Scale(app::kWindowHeight);
    // WS_POPUP 无客户区/非客户区之分，窗口大小就是客户区大小
    int winW = clientW;
    int winH = clientH;

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int x = (sw - winW) / 2;
    int y = (sh - winH) / 2;

    hwnd_ = CreateWindowExW(
        exStyle,
        app::kAppClass, app::kAppTitle,
        style,
        x, y, winW, winH,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);

    if (hwnd_ && hIconApp_) {
        SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hIconApp_));
        SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hIconApp_));
    }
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
    if (msg == s_wmTaskbarCreated && trayAdded_) {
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
    case WM_DPICHANGED: {
        RECT* prc = reinterpret_cast<RECT*>(lp);
        OnDpiChanged(LOWORD(wp), prc);
        return 0;
    }
    case WM_NCHITTEST: {
        int sx = GET_X_LPARAM(lp);
        int sy = GET_Y_LPARAM(lp);
        POINT pt = {sx, sy};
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
        OnLButtonUp();
        return 0;
    case WM_TRAYICON:
        OnTrayIcon(wp, lp);
        return 0;
    case app::WM_RESTORE_REQ:
        RestoreFromTray();
        return 0;
    // 设备选择改为"点击即重新扫描"，不再弹出自绘菜单
    case WM_USER + 200:
        connecting_ = false;
        SetStatus(StatusType::Connected);
        UpdateButtons();
        StartVolumeBinding();
        if (selectedDevice_ >= 0 && selectedDevice_ < (int)devices_.size())
            RegSetStr(L"LastDeviceId", devices_[selectedDevice_].id);
        return 0;
    case WM_USER + 201:
        connecting_ = false;
        SetStatus(StatusType::Disconnected);
        UpdateButtons();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ============ 资源与字体 ============
// 完全自包含：背景与图标均在运行时由 GDI+ 绘制，不加载任何外部文件
void MainWindow::DisposeAssets() {
    DisposeFonts();
}

void MainWindow::DisposeFonts() {
    delete fontLabel_; fontLabel_ = nullptr;
    delete fontName_; fontName_ = nullptr;
    delete fontButton_; fontButton_ = nullptr;
    delete fontPercent_; fontPercent_ = nullptr;
}

void MainWindow::RecreateFonts() {
    DisposeFonts();
    auto Mk = [&](int px) -> Gdiplus::Font* {
        return new Gdiplus::Font(L"Microsoft YaHei UI", static_cast<Gdiplus::REAL>(Scale(px)),
                                 Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    };
    fontLabel_   = Mk(13);
    fontName_    = Mk(18);
    fontButton_  = Mk(20);
    fontPercent_ = Mk(13);
}

void MainWindow::OnDpiChanged(UINT newDpi, RECT* prc) {
    dpi_ = static_cast<int>(newDpi);
    RecreateFonts();
    SetWindowPos(hwnd_, nullptr, prc->left, prc->top,
                 prc->right - prc->left, prc->bottom - prc->top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    OnSize();
    SetWindowRegion();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ============ DWM 玻璃模糊 & 圆形区域 ============
void MainWindow::EnableGlassBlur() {
    MARGINS m = {-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd_, &m);

    DWM_BLURBEHIND bb = {};
    bb.dwFlags = DWM_BB_ENABLE | DWM_BB_BLURREGION;
    bb.fEnable = TRUE;
    bb.hRgnBlur = nullptr;
    DwmEnableBlurBehindWindow(hwnd_, &bb);
}

void MainWindow::SetWindowRegion() {
    if (!hwnd_) return;
    RECT rc;
    GetWindowRect(hwnd_, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    HRGN rgn = CreateEllipticRgn(0, 0, w, h);
    SetWindowRgn(hwnd_, rgn, TRUE);
}

// ============ 图标与托盘 ============
// 优先使用内嵌资源 IDI_APP（含多分辨率，与资源管理器/任务栏图标完全一致）；
// 仅当资源缺失时，回退到运行时用 GDI+ 绘制品牌图标。
HICON MainWindow::CreateAppIcon() {
    HMODULE hMod = GetModuleHandleW(nullptr);
    HICON h = reinterpret_cast<HICON>(LoadImageW(
        hMod, MAKEINTRESOURCE(IDI_APP), IMAGE_ICON, 0, 0, LR_DEFAULTCOLOR));
    if (h) return h;

    // 兜底：运行时用 GDI+ 绘制
    const int S = 64;
    Gdiplus::Bitmap* bmp = new Gdiplus::Bitmap(S, S, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g(bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));

        float cx = S * 0.5f, cy = S * 0.5f;
        float r = S * 0.42f;

        Gdiplus::GraphicsPath circle;
        circle.AddEllipse(cx - r, cy - r, 2 * r, 2 * r);
        Gdiplus::PathGradientBrush pgb(&circle);
        pgb.SetCenterColor(C(255, 150, 136, 245));
        Gdiplus::Color sc[1] = { C(255, 96, 84, 220) };
        int n = 1;
        pgb.SetSurroundColors(sc, &n);
        g.FillPath(&pgb, &circle);

        // 白色电源符号
        Gdiplus::SolidBrush w(C(255, 255, 255, 255));
        float rr = r * 0.52f;
        Gdiplus::Pen pen(C(255, 255, 255, 255), r * 0.16f);
        Gdiplus::GraphicsPath arc;
        arc.AddArc(cx - rr, cy - rr, 2 * rr, 2 * rr, 300.0f, 300.0f);
        g.DrawPath(&pen, &arc);
        Gdiplus::RectF rcLine(cx - r * 0.07f, cy - r * 0.80f, r * 0.14f, r * 0.58f);
        g.FillRectangle(&w, rcLine);
    }

    h = nullptr;
    if (bmp->GetHICON(&h) != Gdiplus::Ok) h = nullptr;
    delete bmp;
    if (h) return h;
    return LoadIconW(nullptr, IDI_APPLICATION);
}

void MainWindow::AddTrayIcon() {
    if (trayAdded_ || !hwnd_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = hIconApp_ ? hIconApp_ : LoadIcon(nullptr, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"不吵队友");
    Shell_NotifyIconW(NIM_ADD, &nid);
    trayAdded_ = true;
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

void MainWindow::HideToTray() { ShowWindow(hwnd_, SW_HIDE); }

void MainWindow::RestoreFromTray() {
    ShowWindow(hwnd_, SW_SHOW);
    ShowWindow(hwnd_, SW_RESTORE);
    SetForegroundWindow(hwnd_);
}

void MainWindow::OnTrayIcon(WPARAM wp, LPARAM lp) {
    if (lp == WM_LBUTTONUP) RestoreFromTray();
    else if (lp == WM_RBUTTONUP) OnTrayMenu();
}

void MainWindow::OnTrayMenu() {
    HMENU hMenu = CreatePopupMenu();
    AppendMenuW(hMenu, MF_STRING, 1, L"显示窗口");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 2, L"退出");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr);
    DestroyMenu(hMenu);
    if (cmd == 1) RestoreFromTray();
    else if (cmd == 2) {
        reallyClosing_ = true;
        RemoveTrayIcon();
        DestroyWindow(hwnd_);
    }
}

// ============ GDI+ 绘制辅助 ============
void MainWindow::DrawBackground(Gdiplus::Graphics* g, const RECT& rcClient) {
    int W = rcClient.right;
    int H = rcClient.bottom;

    // 基础半透明深色：让 DWM 毛玻璃透出桌面，形成真实磨砂质感
    Gdiplus::SolidBrush base(C(150, 24, 26, 44));
    g->FillRectangle(&base, 0, 0, W, H);

    // 顶部柔光：让圆形更立体、更接近苹果控制中心风格
    Gdiplus::GraphicsPath path;
    path.AddRectangle(Gdiplus::Rect(0, 0, W, H));
    Gdiplus::PathGradientBrush pg(&path);
    pg.SetCenterPoint(Gdiplus::PointF(static_cast<Gdiplus::REAL>(W) * 0.5f,
                                  static_cast<Gdiplus::REAL>(H) * 0.12f));
    pg.SetCenterColor(C(70, 120, 130, 220));
    Gdiplus::Color sc[1] = { C(0, 24, 26, 44) };
    int n = 1;
    pg.SetSurroundColors(sc, &n);
    g->FillRectangle(&pg, 0, 0, W, H);
}

void MainWindow::DrawGlassArc(Gdiplus::Graphics* g, float cx, float cy, float rInner, float rOuter,
                              float mathStart, float mathEnd, Gdiplus::Color fill, Gdiplus::Color border) {
    float gdiStart = MathToGdiDeg(mathStart);
    float sweep = -(mathEnd - mathStart);

    float mathEndRad = mathEnd * PI / 180.0f;
    Gdiplus::PointF outerEnd(cx + rOuter * std::cos(mathEndRad), cy - rOuter * std::sin(mathEndRad));
    Gdiplus::PointF innerEnd(cx + rInner * std::cos(mathEndRad), cy - rInner * std::sin(mathEndRad));

    Gdiplus::GraphicsPath path;
    path.AddArc(cx - rOuter, cy - rOuter, rOuter * 2, rOuter * 2, gdiStart, sweep);
    path.AddLine(outerEnd, innerEnd);

    float gdiEnd = MathToGdiDeg(mathEnd);
    path.AddArc(cx - rInner, cy - rInner, rInner * 2, rInner * 2, gdiEnd, -sweep);
    path.CloseFigure();

    // 阴影
    Gdiplus::GraphicsPath shadowPath;
    float so = Scale(2);
    shadowPath.AddArc(cx - rOuter + so, cy - rOuter + so, rOuter * 2, rOuter * 2, gdiStart, sweep);
    Gdiplus::PointF shadowOuterEnd(outerEnd.X + so, outerEnd.Y + so);
    Gdiplus::PointF shadowInnerEnd(innerEnd.X + so, innerEnd.Y + so);
    shadowPath.AddLine(shadowOuterEnd, shadowInnerEnd);
    shadowPath.AddArc(cx - rInner + so, cy - rInner + so, rInner * 2, rInner * 2, gdiEnd, -sweep);
    shadowPath.CloseFigure();
    Gdiplus::SolidBrush shadowBr(C(clr::glassShadow, 0, 0, 0));
    g->FillPath(&shadowBr, &shadowPath);

    // 填充：区域裁剪 + 填充矩形，避免圆角透明处产生黑三角
    Gdiplus::Region rgn(&path);
    Gdiplus::GraphicsState st = g->Save();
    g->SetClip(&rgn);
    Gdiplus::SolidBrush fillBr(fill);
    Gdiplus::RectF rcF(cx - rOuter, cy - rOuter, rOuter * 2, rOuter * 2);
    g->FillRectangle(&fillBr, rcF);
    g->Restore(st);

    if (border.GetAlpha() > 0) {
        Gdiplus::Pen pen(border, static_cast<Gdiplus::REAL>(std::max(1, Scale(1))));
        g->DrawPath(&pen, &path);
    }
}

void MainWindow::DrawLabelText(Gdiplus::Graphics* g, const wchar_t* text, const Gdiplus::Font* font,
                               const Gdiplus::RectF& rc, Gdiplus::StringAlignment hAlign,
                               Gdiplus::Color color) {
    Gdiplus::StringFormat sf;
    sf.SetAlignment(hAlign);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    Gdiplus::SolidBrush br(color);
    g->DrawString(text, -1, font, rc, &sf, &br);
}

void MainWindow::DrawCurvedText(Gdiplus::Graphics* g, const wchar_t* text, const Gdiplus::Font* font,
                                float cx, float cy, float r, float mathCenterAngle,
                                Gdiplus::Color color) {
    if (!text || !*text) return;

    std::wstring chars(text);
    std::vector<float> widths;
    widths.reserve(chars.size());
    const float gap = 2.0f; // 字符间留白（像素），保证整齐
    float totalW = 0.0f;

    Gdiplus::StringFormat sf;
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    for (wchar_t c : chars) {
        wchar_t buf[2] = { c, 0 };
        Gdiplus::RectF bbox;
        g->MeasureString(buf, 1, font, Gdiplus::PointF(0, 0), &sf, &bbox);
        widths.push_back(bbox.Width);
        totalW += bbox.Width + gap;
    }
    if (widths.empty()) return;
    totalW -= gap;

    // 总弧度 = 弧长 / 半径（弧度）转角度
    float totalAngle = (totalW / r) * 180.0f / PI;
    // 字符 0 放在左侧（角度较大的一侧），向右递减 => 从左到右阅读
    float current = mathCenterAngle + totalAngle / 2.0f;

    Gdiplus::SolidBrush br(color);
    sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    for (size_t i = 0; i < chars.size(); ++i) {
        float step = (widths[i] + gap) / r * 180.0f / PI;
        float angle = current - step / 2.0f;   // 本字符中心角
        float rad = angle * PI / 180.0f;
        float x = cx + r * std::cos(rad);
        float y = cy - r * std::sin(rad);
        // 旋转 = 90° - 角度，使文字"向上"指向圆心外侧（不镜像、不倒立）
        float rotation = std::atan2(std::cos(rad), std::sin(rad)) * 180.0f / PI;

        Gdiplus::GraphicsState st = g->Save();
        g->TranslateTransform(x, y);
        g->RotateTransform(rotation);
        wchar_t buf[2] = { chars[i], 0 };
        Gdiplus::RectF rc(-widths[i] / 2.0f, -widths[i] / 2.0f, widths[i], widths[i]);
        g->DrawString(buf, 1, font, rc, &sf, &br);
        g->Restore(st);

        current -= step;
    }
}

// ============ 图标路径 ============
void MainWindow::BuildIconPath(Gdiplus::GraphicsPath* path, float cx, float cy, float r, int iconId) {
    switch (iconId) {
    case ICON_POWER: {
        // 电源：圆环缺顶 + 竖线（用 Pen 描边 + Widen 变成可填充区域）
        float rOuter = r * 0.55f;
        float lineLen = r * 0.85f;
        float stroke = r * 0.22f;
        Gdiplus::Pen pen(Gdiplus::Color(255, 255, 255, 255), stroke);
        Gdiplus::GraphicsPath arc;
        arc.AddArc(cx - rOuter, cy - rOuter, rOuter * 2, rOuter * 2, 300.0f, 300.0f);
        arc.Widen(&pen);
        path->AddPath(&arc, FALSE);
        Gdiplus::GraphicsPath line;
        line.AddLine(cx, cy - lineLen, cx, cy);
        line.Widen(&pen);
        path->AddPath(&line, FALSE);
        break;
    }
    case ICON_PREV: {
        // 左箭头：实心三角形
        Gdiplus::PointF pts[] = {
            { cx - r * 0.5f, cy },
            { cx + r * 0.3f, cy - r * 0.6f },
            { cx + r * 0.3f, cy + r * 0.6f }
        };
        path->AddPolygon(pts, 3);
        break;
    }
    case ICON_NEXT: {
        // 右箭头：实心三角形
        Gdiplus::PointF pts[] = {
            { cx + r * 0.5f, cy },
            { cx - r * 0.3f, cy - r * 0.6f },
            { cx - r * 0.3f, cy + r * 0.6f }
        };
        path->AddPolygon(pts, 3);
        break;
    }
    case ICON_MIN: {
        // 最小化：横线
        float h = r * 0.15f;
        Gdiplus::RectF rc(cx - r * 0.5f, cy - h / 2, r, h);
        path->AddRectangle(rc);
        break;
    }
    case ICON_CLOSE: {
        // 关闭：X
        float stroke = r * 0.18f;
        Gdiplus::GraphicsPath lines;
        lines.AddLine(cx - r * 0.4f, cy - r * 0.4f, cx + r * 0.4f, cy + r * 0.4f);
        lines.AddLine(cx + r * 0.4f, cy - r * 0.4f, cx - r * 0.4f, cy + r * 0.4f);
        Gdiplus::Pen pen(Gdiplus::Color(255, 255, 255, 255), stroke);
        lines.Widen(&pen);
        path->AddPath(&lines, FALSE);
        break;
    }
    }
}

void MainWindow::DrawIconPath(Gdiplus::Graphics* g, float cx, float cy, float r, int iconId) {
    Gdiplus::GraphicsPath path;
    BuildIconPath(&path, cx, cy, r, iconId);
    path.SetFillMode(Gdiplus::FillModeWinding);
    Gdiplus::SolidBrush br(clr::White());
    g->FillPath(&br, &path);
}

// ============ 设备弧形条 ============
void MainWindow::DrawDeviceArc(Gdiplus::Graphics* g, bool hover) {
    Gdiplus::Color fill = hover ? C(clr::glassFillHover, 255, 255, 255)
                                : C(clr::glassFill, 255, 255, 255);
    Gdiplus::Color border = hover ? C(clr::glassBorderHover, 255, 255, 255)
                                  : C(clr::glassBorder, 255, 255, 255);
    DrawGlassArc(g, center_.x, center_.y, R_arcInner_, R_arcOuter_,
                 arcDevStart_, arcDevEnd_, fill, border);

    // 设备名（弯曲沿弧）
    std::wstring txt = L"点击选择蓝牙设备";
    if (selectedDevice_ >= 0 && selectedDevice_ < (int)devices_.size())
        txt = SimplifyDeviceName(devices_[selectedDevice_].name);

    Gdiplus::Color color = (selectedDevice_ >= 0) ? clr::White() : clr::TextSec();
    float rMid = (R_arcInner_ + R_arcOuter_) / 2.0f;
    DrawCurvedText(g, txt.c_str(), fontName_, center_.x, center_.y, rMid, 90.0f, color);
}

// ============ 音量弧形条 ============
void MainWindow::DrawVolumeArc(Gdiplus::Graphics* g) {
    DrawGlassArc(g, center_.x, center_.y, R_arcInner_, R_arcOuter_,
                 arcVolStart_, arcVolEnd_, C(clr::glassFill, 255, 255, 255),
                 C(clr::glassBorder, 255, 255, 255));

    // 滑轨：在弧形条中间画一条更细的玻璃轨道
    float rMid = (R_arcInner_ + R_arcOuter_) / 2.0f;
    float trackThickness = Scale(12);
    // 轨道背景
    DrawGlassArc(g, center_.x, center_.y, rMid - trackThickness / 2, rMid + trackThickness / 2,
                 arcVolStart_, arcVolEnd_, C(25, 255, 255, 255), C(60, 255, 255, 255));

    // 已填充部分
    float fillEndAngle = arcVolStart_ + (arcVolEnd_ - arcVolStart_) * sliderValue_;
    if (fillEndAngle > arcVolStart_) {
        Gdiplus::GraphicsPath fillPath;
        float rOuter = rMid + trackThickness / 2;
        float rInner = rMid - trackThickness / 2;
        float gdiStart = MathToGdiDeg(arcVolStart_);
        float sweep = -(fillEndAngle - arcVolStart_);
        fillPath.AddArc(center_.x - rOuter, center_.y - rOuter, rOuter * 2, rOuter * 2, gdiStart, sweep);
        float endRad = fillEndAngle * PI / 180.0f;
        Gdiplus::PointF outerEnd(center_.x + rOuter * std::cos(endRad),
                                 center_.y - rOuter * std::sin(endRad));
        Gdiplus::PointF innerEnd(center_.x + rInner * std::cos(endRad),
                                 center_.y - rInner * std::sin(endRad));
        fillPath.AddLine(outerEnd, innerEnd);
        fillPath.AddArc(center_.x - rInner, center_.y - rInner, rInner * 2, rInner * 2,
                        MathToGdiDeg(fillEndAngle), -sweep);
        fillPath.CloseFigure();
        Gdiplus::SolidBrush fillBr(clr::Primary());
        g->FillPath(&fillBr, &fillPath);
    }

    // 滑块头（白色圆 + 阴影）
    float angle = arcVolStart_ + (arcVolEnd_ - arcVolStart_) * sliderValue_;
    float rad = angle * PI / 180.0f;
    float tx = center_.x + rMid * std::cos(rad);
    float ty = center_.y - rMid * std::sin(rad);
    int thumbR = Scale(10);
    Gdiplus::GraphicsPath shadow;
    shadow.AddEllipse(static_cast<Gdiplus::REAL>(tx - thumbR + Scale(2)),
                      static_cast<Gdiplus::REAL>(ty - thumbR + Scale(2)),
                      static_cast<Gdiplus::REAL>(thumbR * 2),
                      static_cast<Gdiplus::REAL>(thumbR * 2));
    Gdiplus::SolidBrush shadowBr(C(45, 0, 0, 0));
    g->FillPath(&shadowBr, &shadow);

    Gdiplus::GraphicsPath thumb;
    thumb.AddEllipse(static_cast<Gdiplus::REAL>(tx - thumbR),
                     static_cast<Gdiplus::REAL>(ty - thumbR),
                     static_cast<Gdiplus::REAL>(thumbR * 2),
                     static_cast<Gdiplus::REAL>(thumbR * 2));
    Gdiplus::SolidBrush thumbBr(clr::White());
    g->FillPath(&thumbBr, &thumb);
    Gdiplus::Pen thumbPen(C(35, 0, 0, 0), 1.0f);
    g->DrawPath(&thumbPen, &thumb);

    // 百分比标签在滑块上方（加宽并限制在圆内，修复 100% 被裁切）
    wchar_t buf[16];
    swprintf(buf, 16, L"%d%%", static_cast<int>(sliderValue_ * 100));
    float halfW = Scale(28);
    float halfH = Scale(10);
    float px = tx;
    float py = ty - Scale(26);
    float minX = center_.x - R_ + Scale(10) + halfW;
    float maxX = center_.x + R_ - Scale(10) - halfW;
    float minY = center_.y - R_ + Scale(10) + halfH;
    float maxY = center_.y + R_ - Scale(10) - halfH;
    if (px < minX) px = minX; else if (px > maxX) px = maxX;
    if (py < minY) py = minY; else if (py > maxY) py = maxY;
    Gdiplus::RectF rcPct(px - halfW, py - halfH, halfW * 2, halfH * 2);
    DrawLabelText(g, buf, fontPercent_, rcPct, Gdiplus::StringAlignmentCenter, clr::PrimaryLight());
}

// ============ 中心电源按钮 ============
void MainWindow::DrawPowerButton(Gdiplus::Graphics* g, bool hover, bool pressed) {
    bool active = btAudio_.IsConnected();
    bool disabled = !IsPowerEnabled();

    Gdiplus::Color fill, border, iconColor;
    if (active) {
        fill = disabled ? C(120, 255, 69, 58) : (hover ? C(235, 255, 90, 82) : C(210, 255, 69, 58));
        border = C(80, 255, 255, 255);
        iconColor = clr::White();
    } else {
        fill = disabled ? C(60, 255, 255, 255) : (hover ? C(240, 124, 110, 255) : C(225, 108, 92, 231));
        border = C(80, 255, 255, 255);
        iconColor = clr::White();
    }

    if (pressed && !disabled) fill = C(180, 90, 76, 214);

    // 阴影
    Gdiplus::GraphicsPath shadow;
    shadow.AddEllipse(center_.x - R_power_ + Scale(2), center_.y - R_power_ + Scale(2),
                      R_power_ * 2, R_power_ * 2);
    Gdiplus::SolidBrush shadowBr(C(clr::glassShadow, 0, 0, 0));
    g->FillPath(&shadowBr, &shadow);

    // 主体圆
    Gdiplus::GraphicsPath circle;
    circle.AddEllipse(center_.x - R_power_, center_.y - R_power_, R_power_ * 2, R_power_ * 2);
    Gdiplus::Region rgn(&circle);
    Gdiplus::GraphicsState st = g->Save();
    g->SetClip(&rgn);
    Gdiplus::SolidBrush fillBr(fill);
    Gdiplus::RectF rcF(center_.x - R_power_, center_.y - R_power_, R_power_ * 2, R_power_ * 2);
    g->FillRectangle(&fillBr, rcF);
    g->Restore(st);

    Gdiplus::Pen pen(border, static_cast<Gdiplus::REAL>(std::max(1, Scale(1))));
    g->DrawPath(&pen, &circle);

    // 图标
    DrawIconPath(g, center_.x, center_.y, R_power_ * 0.6f, ICON_POWER);
}

// ============ 小按钮（上一/下一/最小化/关闭） ============
void MainWindow::DrawSmallButton(Gdiplus::Graphics* g, float cx, float cy, float r,
                                 int iconId, bool hover, bool pressed) {
    Gdiplus::Color fill = hover ? C(60, 255, 255, 255) : C(35, 255, 255, 255);
    Gdiplus::Color border = hover ? C(100, 255, 255, 255) : C(70, 255, 255, 255);

    if (pressed) fill = C(90, 255, 255, 255);

    Gdiplus::GraphicsPath circle;
    circle.AddEllipse(cx - r, cy - r, r * 2, r * 2);
    Gdiplus::Region rgn(&circle);
    Gdiplus::GraphicsState st = g->Save();
    g->SetClip(&rgn);
    Gdiplus::SolidBrush fillBr(fill);
    Gdiplus::RectF rcF(cx - r, cy - r, r * 2, r * 2);
    g->FillRectangle(&fillBr, rcF);
    g->Restore(st);

    Gdiplus::Pen pen(border, 1.0f);
    g->DrawPath(&pen, &circle);

    DrawIconPath(g, cx, cy, r * 0.65f, iconId);
}

// ============ 状态指示灯 ============
void MainWindow::DrawStatusLight(Gdiplus::Graphics* g) {
    Gdiplus::Color c;
    switch (statusType_) {
    case StatusType::Connected:    c = clr::Connected();    break;
    case StatusType::Connecting:   c = clr::Connecting();   break;
    default:                        c = clr::Disconnected(); break;
    }

    float cx = statusCenter_.x;
    float cy = statusCenter_.y;
    float r = R_status_;

    // 外发光
    float glow = r + Scale(8);
    Gdiplus::SolidBrush glowBr(C(55, c.GetR(), c.GetG(), c.GetB()));
    g->FillEllipse(&glowBr, cx - glow / 2, cy - glow / 2, glow, glow);

    // 灯体
    Gdiplus::SolidBrush dotBr(c);
    g->FillEllipse(&dotBr, cx - r, cy - r, r * 2, r * 2);
}

// 设备选择改为点击即重新扫描，自绘菜单已移除

// ============ 窗口绘制 ============
void MainWindow::OnPaint(HDC hdc) {
    RECT rcClient;
    GetClientRect(hwnd_, &rcClient);
    int W = rcClient.right;
    int H = rcClient.bottom;

    // 离屏双缓冲：所有内容先画到内存位图，再一次性贴回窗口，
    // 避免鼠标移动导致整窗重绘时出现的闪烁
    Gdiplus::Bitmap bmp(W, H, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        g.SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);

        DrawBackground(&g, rcClient);
        DrawDeviceArc(&g, hoverArea_ == HitArea::DeviceArc);
        DrawVolumeArc(&g);
        DrawPowerButton(&g, hoverArea_ == HitArea::Power, pressedArea_ == HitArea::Power);
        DrawSmallButton(&g, center_.x - D_prevNext_, center_.y, R_small_, ICON_PREV,
                        hoverArea_ == HitArea::Prev, pressedArea_ == HitArea::Prev);
        DrawSmallButton(&g, center_.x + D_prevNext_, center_.y, R_small_, ICON_NEXT,
                        hoverArea_ == HitArea::Next, pressedArea_ == HitArea::Next);
        DrawSmallButton(&g, center_.x - D_minClose_, center_.y, R_small_, ICON_MIN,
                        hoverArea_ == HitArea::Min, pressedArea_ == HitArea::Min);
        DrawSmallButton(&g, center_.x + D_minClose_, center_.y, R_small_, ICON_CLOSE,
                        hoverArea_ == HitArea::Close, pressedArea_ == HitArea::Close);
        DrawStatusLight(&g);
    }

    Gdiplus::Graphics screen(hdc);
    screen.SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);
    // SourceCopy：用位图（含 alpha）直接覆盖窗口 DC，杜绝残影
    screen.SetCompositingMode(Gdiplus::CompositingModeSourceCopy);
    screen.DrawImage(&bmp, 0, 0);
}

// ============ 布局 ============
void MainWindow::OnSize() {
    RECT rcClient;
    GetClientRect(hwnd_, &rcClient);
    int W = rcClient.right;
    int H = rcClient.bottom;

    center_.x = static_cast<float>(W) / 2.0f;
    center_.y = static_cast<float>(H) / 2.0f;
    R_ = std::min(W, H) / 2.0f;

    // 相对于 400×400 逻辑像素的缩放因子
    float s = R_ / 200.0f;

    R_power_ = 55.0f * s;
    R_small_ = 22.0f * s;
    D_prevNext_ = 136.0f * s;
    D_minClose_ = 86.0f * s;
    R_arcInner_ = 110.0f * s;
    R_arcOuter_ = 140.0f * s;
    R_volTrack_ = 125.0f * s;

    arcDevStart_ = 35.0f;
    arcDevEnd_ = 145.0f;
    arcVolStart_ = 215.0f;
    arcVolEnd_ = 325.0f;

    statusCenter_.x = center_.x;
    statusCenter_.y = center_.y + (168.0f * s);
    R_status_ = 11.0f * s;
}

// ============ 命中测试 ============
MainWindow::HitArea MainWindow::HitTest(int x, int y) const {
    float dx = static_cast<float>(x) - center_.x;
    float dy = static_cast<float>(y) - center_.y;
    float dist = std::sqrt(dx * dx + dy * dy);

    if (dist <= R_power_) return HitArea::Power;

    // 上一/下一（离中心更远）
    float dxPrev = x - (center_.x - D_prevNext_);
    float dxNext = x - (center_.x + D_prevNext_);
    if (std::sqrt(dxPrev * dxPrev + dy * dy) <= R_small_) return HitArea::Prev;
    if (std::sqrt(dxNext * dxNext + dy * dy) <= R_small_) return HitArea::Next;

    // 最小化/关闭（更靠近中心）
    float dxMin = x - (center_.x - D_minClose_);
    float dxClose = x - (center_.x + D_minClose_);
    if (std::sqrt(dxMin * dxMin + dy * dy) <= R_small_) return HitArea::Min;
    if (std::sqrt(dxClose * dxClose + dy * dy) <= R_small_) return HitArea::Close;

    // 设备弧
    if (dist >= R_arcInner_ && dist <= R_arcOuter_) {
        float angle = PointToMathAngle(center_.x, center_.y, x, y);
        if (angle >= arcDevStart_ && angle <= arcDevEnd_) return HitArea::DeviceArc;
    }

    // 音量弧
    if (HitTestVolumeArc(x, y)) return HitArea::VolumeArc;

    return HitArea::None;
}

bool MainWindow::HitTestVolumeArc(int x, int y) const {
    float dx = static_cast<float>(x) - center_.x;
    float dy = static_cast<float>(y) - center_.y;
    float dist = std::sqrt(dx * dx + dy * dy);
    if (dist < R_arcInner_ - Scale(8) || dist > R_arcOuter_ + Scale(8)) return false;
    float angle = PointToMathAngle(center_.x, center_.y, x, y);
    return angle >= arcVolStart_ && angle <= arcVolEnd_;
}

// ============ 鼠标交互 ============
bool MainWindow::IsPowerEnabled() const {
    bool busy = refreshing_ || connecting_;
    bool active = btAudio_.IsConnected();
    return !busy && (active || selectedDevice_ >= 0);
}

void MainWindow::UpdateHover(int x, int y) {
    HitArea area = HitTest(x, y);
    if (area != hoverArea_) {
        hoverArea_ = area;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::OnMouseMove(int x, int y) {
    if (draggingVolume_) {
        SetVolumeFromPoint(x, y);
    }
    if (!mouseTracked_) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd_;
        TrackMouseEvent(&tme);
        mouseTracked_ = true;
    }
    UpdateHover(x, y);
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
    if (area == HitArea::Power && !IsPowerEnabled()) {
        pressedArea_ = HitArea::None;
        return;
    }
    pressedArea_ = area;

    if (area == HitArea::VolumeArc && HitTestVolumeArc(x, y)) {
        draggingVolume_ = true;
        SetCapture(hwnd_);
        SetVolumeFromPoint(x, y);
        return;
    }

    if (area == HitArea::Power && IsPowerEnabled()) {
        SetCapture(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (area == HitArea::Prev) {
        SetCapture(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (area == HitArea::Next) {
        SetCapture(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (area == HitArea::Min) {
        SetCapture(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    if (area == HitArea::Close) {
        SetCapture(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (area == HitArea::DeviceArc && !refreshing_) {
        OnDeviceArcClick();
    }
}

void MainWindow::OnLButtonUp() {
    if (draggingVolume_) {
        draggingVolume_ = false;
        ReleaseCapture();
        pressedArea_ = HitArea::None;
        return;
    }

    HitArea action = pressedArea_;
    pressedArea_ = HitArea::None;
    ReleaseCapture();

    POINT pt; GetCursorPos(&pt);
    ScreenToClient(hwnd_, &pt);
    HitArea now = HitTest(pt.x, pt.y);
    if (action != now) return; // 手指移出后不算点击

    switch (action) {
    case HitArea::Power:
        if (!connecting_ && btAudio_.IsConnected()) OnStop();
        else if (!connecting_) OnStart();
        break;
    case HitArea::Prev: OnPrevDevice(); break;
    case HitArea::Next: OnNextDevice(); break;
    case HitArea::Min:  OnMinimize(); break;
    case HitArea::Close: OnCloseToTray(); break;
    default: break;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

LRESULT MainWindow::OnNcHitTest(int x, int y) {
    HitArea area = HitTest(x, y);
    return area == HitArea::None ? HTCAPTION : HTCLIENT;
}

void MainWindow::SetVolumeFromPoint(int x, int y) {
    float angle = PointToMathAngle(center_.x, center_.y, x, y);
    if (angle < arcVolStart_) angle = arcVolStart_;
    if (angle > arcVolEnd_) angle = arcVolEnd_;
    float v = (angle - arcVolStart_) / (arcVolEnd_ - arcVolStart_);
    sliderValue_ = v;
    OnVolumeChanged(v);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ============ 生命周期 ============
void MainWindow::OnCreate() {
    // 恢复上次设置：上次选择的设备 + 上次音量
    lastDeviceId_ = RegGetStr(L"LastDeviceId");
    float v = RegGetFloat(L"LastVolume", 1.0f);
    if (v < 0.0f || v > 1.0f) v = 1.0f;
    sliderValue_ = v;

    OnSize();
    SetWindowRegion();

    EnableGlassBlur();

    btAudio_.SetConnectCallback([this](bool ok) {
        if (hwnd_) PostMessageW(hwnd_, ok ? (WM_USER + 200) : (WM_USER + 201), 0, 0);
    });

    if (btAudio_.Init()) {
        SetStatus(StatusType::Disconnected);
        RefreshDevices();
    } else {
        SetStatus(StatusType::Disconnected);
    }

    AddTrayIcon();
}

void MainWindow::OnDestroy() {
    reallyClosing_ = true;
    RemoveTrayIcon();
    btAudio_.Disconnect();
    if (volThread_.joinable()) volThread_.join();
}

// ============ 业务逻辑 ============
void MainWindow::RefreshDevices() {
    refreshing_ = true;
    UpdateButtons();

    devices_ = btAudio_.EnumerateDevices();

    // 恢复上次连接/选择的设备（仅当当前尚未选择时）
    if (selectedDevice_ < 0 && !lastDeviceId_.empty()) {
        for (int i = 0; i < (int)devices_.size(); ++i) {
            if (devices_[i].id == lastDeviceId_) { selectedDevice_ = i; break; }
        }
    }
    if (selectedDevice_ < 0 && !devices_.empty()) selectedDevice_ = 0;
    else if (selectedDevice_ >= (int)devices_.size())
        selectedDevice_ = devices_.empty() ? -1 : 0;

    InvalidateRect(hwnd_, nullptr, FALSE);
    refreshing_ = false;
    UpdateButtons();
}

void MainWindow::OnDeviceArcClick() {
    if (refreshing_) return;
    RefreshDevices(); // 点击设备弧即重新扫描并刷新循环设备列表
}

void MainWindow::OnSelectDevice(int idx) {
    if (idx < 0 || idx >= (int)devices_.size()) return;
    selectedDevice_ = idx;
    if (selectedDevice_ >= 0 && selectedDevice_ < (int)devices_.size())
        RegSetStr(L"LastDeviceId", devices_[selectedDevice_].id);
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateButtons();
}

void MainWindow::OnPrevDevice() {
    if (refreshing_ || connecting_) return;
    RefreshDevices();
    if (devices_.empty()) return;
    if (selectedDevice_ < 0) selectedDevice_ = 0;
    selectedDevice_ = (selectedDevice_ - 1 + (int)devices_.size()) % (int)devices_.size();
    RegSetStr(L"LastDeviceId", devices_[selectedDevice_].id);
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateButtons();
}

void MainWindow::OnNextDevice() {
    if (refreshing_ || connecting_) return;
    RefreshDevices();
    if (devices_.empty()) return;
    if (selectedDevice_ < 0) selectedDevice_ = 0;
    selectedDevice_ = (selectedDevice_ + 1) % (int)devices_.size();
    RegSetStr(L"LastDeviceId", devices_[selectedDevice_].id);
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateButtons();
}

void MainWindow::OnMinimize() { ShowWindow(hwnd_, SW_MINIMIZE); }

void MainWindow::OnCloseToTray() { HideToTray(); }

void MainWindow::OnStart() {
    if (connecting_ || btAudio_.IsConnected()) return;
    if (selectedDevice_ < 0 || selectedDevice_ >= (int)devices_.size()) {
        MessageBoxW(hwnd_, L"请先选择蓝牙设备", app::kAppTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }
    const auto& dev = devices_[selectedDevice_];
    connecting_ = true;
    SetStatus(StatusType::Connecting);
    UpdateButtons();
    if (!btAudio_.Connect(dev.id)) {
        connecting_ = false;
        SetStatus(StatusType::Disconnected);
        UpdateButtons();
    }
}

void MainWindow::OnStop() {
    btAudio_.Disconnect();
    if (volThread_.joinable()) volThread_.join();
    connecting_ = false;
    SetStatus(StatusType::Disconnected);
    UpdateButtons();
}

void MainWindow::OnVolumeChanged(float ratio) {
    if (btVolume_.IsBound()) btVolume_.SetVolume(ratio);
    RegSetFloat(L"LastVolume", ratio);
}

void MainWindow::SetStatus(StatusType type) {
    statusType_ = type;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::UpdateButtons() {
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::StartVolumeBinding() {
    if (selectedDevice_ < 0 || selectedDevice_ >= (int)devices_.size()) return;
    const auto& dev = devices_[selectedDevice_];
    if (volThread_.joinable()) volThread_.join();
    volThread_ = std::thread([this, name = dev.name, addr = dev.btAddr]() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (int i = 0; i < 40 && btAudio_.IsConnected(); i++) {
            if (btVolume_.BindToDevice(name, addr)) {
                btVolume_.SetVolume(sliderValue_);
                break;
            }
            Sleep(1000);
        }
        CoUninitialize();
    });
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
            for (auto& c : suf) c = towlower(c);
            if (suf.empty()) continue;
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
        } else { out += c; space = false; }
    }
    size_t a = 0, b = out.size();
    while (a < b && (out[a] == L' ' || out[a] == L'\t')) a++;
    while (b > a && (out[b - 1] == L' ' || out[b - 1] == L'\t')) b--;
    return out.substr(a, b - a);
}

} // namespace win

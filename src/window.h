#pragma once
// window.h - 主窗口实现（圆形 Apple 风格毛玻璃 / GDI+ / 不吵队友）
#include "app.h"
#include "audio.h"
#include "bt_audio.h"
#include <shellapi.h>
#include <windows.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <vector>
#include <thread>
#include <string>

namespace win {

constexpr UINT WM_TRAYICON = WM_USER + 300;
constexpr UINT WM_TASKBAR_CREATED = WM_USER + 301;

// 连接状态（只驱动状态指示灯颜色）
enum class StatusType { Disconnected, Connecting, Connected };

class MainWindow {
public:
    MainWindow();
    ~MainWindow();
    bool Create();
    void Show(int cmdShow);
    int MessageLoop();
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

private:
    // 设备名简化：去掉括号/后缀，只留下干净型号
    static std::wstring SimplifyDeviceName(const std::wstring& raw);

    // DPI 缩放：逻辑 px -> 物理 px
    int Scale(int v) const { return MulDiv(v, dpi_, 96); }

    void OnCreate();
    void OnDestroy();
    void OnSize();
    void OnDpiChanged(UINT newDpi, RECT* prc);

    // 绘制（全部在父窗口一层完成）
    void OnPaint(HDC hdc);

    void DisposeAssets();
    void DisposeFonts();
    void RecreateFonts();
    void EnableGlassBlur();
    void SetWindowRegion();

    // GDI+ 绘制辅助
    void DrawBackground(Gdiplus::Graphics* g, const RECT& rcClient);
    void DrawGlassArc(Gdiplus::Graphics* g, float cx, float cy, float rInner, float rOuter,
                      float mathStart, float mathEnd, Gdiplus::Color fill, Gdiplus::Color border);
    void DrawDeviceArc(Gdiplus::Graphics* g, bool hover);
    void DrawVolumeArc(Gdiplus::Graphics* g);
    void DrawPowerButton(Gdiplus::Graphics* g, bool hover, bool pressed);
    void DrawSmallButton(Gdiplus::Graphics* g, float cx, float cy, float r,
                         int iconId, bool hover, bool pressed);
    void DrawIconPath(Gdiplus::Graphics* g, float cx, float cy, float r, int iconId);
    void DrawStatusLight(Gdiplus::Graphics* g);
    void DrawCurvedText(Gdiplus::Graphics* g, const wchar_t* text, const Gdiplus::Font* font,
                        float cx, float cy, float r, float mathCenterAngle,
                        Gdiplus::Color color);
    void DrawLabelText(Gdiplus::Graphics* g, const wchar_t* text, const Gdiplus::Font* font,
                       const Gdiplus::RectF& rc, Gdiplus::StringAlignment hAlign,
                       Gdiplus::Color color);

    // 图标路径生成（iconId）
    enum { ICON_POWER = 1, ICON_PREV, ICON_NEXT, ICON_MIN, ICON_CLOSE };
    void BuildIconPath(Gdiplus::GraphicsPath* path, float cx, float cy, float r, int iconId);

    // 消息/交互
    void OnLButtonDown(int x, int y);
    void OnMouseMove(int x, int y);
    void OnMouseLeave();
    void OnLButtonUp();
    void UpdateHover(int x, int y);
    LRESULT OnNcHitTest(int x, int y);

    // 业务
    void OnStart();
    void OnStop();
    void OnDeviceArcClick();
    void OnSelectDevice(int idx);
    void OnPrevDevice();
    void OnNextDevice();
    void OnMinimize();
    void OnCloseToTray();
    void OnVolumeChanged(float ratio);
    void StartVolumeBinding();
    void RefreshDevices();
    void SetStatus(StatusType type);
    void UpdateButtons();
    bool IsPowerEnabled() const;

    // 命中区域
    enum class HitArea { None, Power, Prev, Next, Min, Close, DeviceArc, VolumeArc };
    HitArea HitTest(int x, int y) const;
    bool HitTestVolumeArc(int x, int y) const;
    void SetVolumeFromPoint(int x, int y);

    // 托盘
    void AddTrayIcon();
    void RemoveTrayIcon();
    void HideToTray();
    void RestoreFromTray();
    void OnTrayIcon(WPARAM wp, LPARAM lp);
    void OnTrayMenu();
    HICON CreateAppIcon();

    HWND hwnd_ = nullptr;

    // 状态
    std::vector<bt_audio::BtAudioDevice> devices_;
    int selectedDevice_ = -1;
    std::wstring lastDeviceId_;   // 上次连接/选择的设备 id（持久化）
    bool draggingVolume_ = false;
    float sliderValue_ = 1.0f;
    bool connecting_ = false;
    bool refreshing_ = false;
    StatusType statusType_ = StatusType::Disconnected;
    bool mouseTracked_ = false;
    bool trayAdded_ = false;
    bool reallyClosing_ = false;

    // 悬停/按下
    HitArea hoverArea_ = HitArea::None;
    HitArea pressedArea_ = HitArea::None;

    HICON hIconApp_ = nullptr;

    // 音频
    audio::BtVolumeControl btVolume_;
    bt_audio::BtAudioConnection btAudio_;
    std::thread volThread_;

    // DPI
    int dpi_ = 96;

    // GDI+ 字体
    Gdiplus::Font* fontLabel_ = nullptr;
    Gdiplus::Font* fontName_ = nullptr;
    Gdiplus::Font* fontButton_ = nullptr;
    Gdiplus::Font* fontPercent_ = nullptr;

    // 圆形布局参数（物理像素，在 OnSize 中计算）
    struct PointF { float x, y; };
    PointF center_;
    float R_ = 0;          // 窗口半径
    float R_power_ = 0;    // 中心按钮半径
    float R_small_ = 0;    // 小按钮半径
    float D_prevNext_ = 0; // 上一/下一按钮中心距
    float D_minClose_ = 0; // 最小化/关闭按钮中心距
    float R_arcInner_ = 0; // 弧形条内半径
    float R_arcOuter_ = 0; // 弧形条外半径
    float arcDevStart_ = 0, arcDevEnd_ = 0;   // 设备弧起止角度（弧度，数学角度 0=右 CCW）
    float arcVolStart_ = 0, arcVolEnd_ = 0;   // 音量弧起止角度
    float R_volTrack_ = 0; // 音量滑轨半径
    float R_status_ = 0;   // 状态灯半径
    PointF statusCenter_;
};

} // namespace win

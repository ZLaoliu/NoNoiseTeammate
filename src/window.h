#pragma once
// window.h - 主窗口实现（现代暗色圆角卡片 / GDI+ 双缓冲 / DPI 自适应）
#include "app.h"
#include "audio.h"
#include "bt_audio.h"
#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <vector>
#include <thread>
#include <atomic>
#include <string>

namespace win {

class MainWindow {
public:
    MainWindow();
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    bool Create();
    void Show(int cmdShow);
    int MessageLoop();
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    static std::wstring SimplifyDeviceName(const std::wstring& raw);

private:
    int Scale(int v) const { return MulDiv(v, dpi_, 96); }
    float ScaleF(float v) const { return v * static_cast<float>(dpi_) / 96.0f; }

    void OnCreate();
    void OnDestroy();
    void OnSize();
    void OnDpiChanged(UINT newDpi, const RECT* prc);
    void OnPaint(HDC hdc);
    void OnMouseMove(int x, int y);
    void OnMouseLeave();
    void OnLButtonDown(int x, int y);
    void OnLButtonUp(int x, int y);
    void OnMouseWheel(short delta);
    void OnCaptureChanged();
    LRESULT OnNcHitTest(int x, int y);

    void ConfigureDwmWindow();
    void RecreateFonts();
    void DisposeFonts();
    void LoadAppIcons();
    void ReleaseAppIcons();

    // 绘制模块
    void DrawBackground(Gdiplus::Graphics* g, int w, int h);
    void DrawHeader(Gdiplus::Graphics* g, int w);
    void DrawDeviceCard(Gdiplus::Graphics* g);
    void DrawOutputCard(Gdiplus::Graphics* g);
    void DrawVolumeCard(Gdiplus::Graphics* g);
    void DrawPowerButton(Gdiplus::Graphics* g);
    void DrawFooter(Gdiplus::Graphics* g);

    // 交互命中区
    enum class HitArea {
        None,
        MinBtn,
        CloseBtn,
        RefreshBtn,
        PrevBtn,
        NextBtn,
        DeviceBox,
        OutputBox,
        MuteBtn,
        VolumeSlider,
        PowerBtn
    };
    HitArea HitTest(int x, int y) const;
    void UpdateVolumeFromX(int x);

    // 业务控制
    void StartAsyncScan();
    void OnDevicesScanned(WPARAM seq, bt_audio::ScanResult* res);
    void SelectDeviceByIndex(int idx);
    void ShowDevicePopupMenu();
    void ShowOutputPopupMenu();
    void RefreshOutputLabel();
    void OnStartOrCancel();
    void OnStop();
    void OnToggleMute();
    void ApplyVolume(float ratio);

    // 托盘与离屏缓冲
    void AddTrayIcon();
    void UpdateTrayTip();
    void RemoveTrayIcon();
    void HideToTray();
    void RestoreFromTray();
    void OnTrayIcon(LPARAM lp);
    void OnTrayMenu();
    void DisposeBackBuffer();

    HWND hwnd_ = nullptr;
    HICON hIconBig_ = nullptr;
    HICON hIconSmall_ = nullptr;
    bool ownsIconBig_ = false;
    bool ownsIconSmall_ = false;
    int dpi_ = 96;
    bool dwmRounded_ = false;

    // 布局矩形（物理像素，OnSize 计算）
    Gdiplus::RectF rcMin_{};
    Gdiplus::RectF rcClose_{};
    Gdiplus::RectF rcDevCard_{};
    Gdiplus::RectF rcRefresh_{};
    Gdiplus::RectF rcDeviceBox_{};
    Gdiplus::RectF rcPrev_{};
    Gdiplus::RectF rcNext_{};
    Gdiplus::RectF rcOutCard_{};
    Gdiplus::RectF rcOutBox_{};
    Gdiplus::RectF rcVolCard_{};
    Gdiplus::RectF rcMute_{};
    Gdiplus::RectF rcSliderHit_{};
    Gdiplus::RectF rcSliderTrack_{};
    Gdiplus::RectF rcPower_{};
    Gdiplus::RectF rcFooter_{};

    // 状态
    std::vector<bt_audio::BtAudioDevice> devices_;
    int selectedDevice_ = -1;
    std::wstring lastDeviceId_;
    std::wstring selectedRenderId_;
    std::wstring selectedRenderName_ = L"跟随系统默认输出";

    app::ConnState connState_ = app::ConnState::Disconnected;
    app::AudioState audioState_ = app::AudioState::Idle;
    bool sessionBound_ = false;
    float audioPeak_ = 0.0f;
    std::wstring statusDetail_;

    float volume_ = 0.85f;
    bool muted_ = false;
    bool draggingVolume_ = false;
    std::atomic<bool> scanning_{false};
    bool menuOpen_ = false;
    std::atomic<uint32_t> scanSeq_{0};
    std::thread scanTh_;

    HitArea hoverArea_ = HitArea::None;
    HitArea pressedArea_ = HitArea::None;
    bool mouseTracked_ = false;
    bool trayAdded_ = false;
    bool reallyClosing_ = false;

    // 字体资源
    Gdiplus::Font* fontTitle_ = nullptr;
    Gdiplus::Font* fontCardTitle_ = nullptr;
    Gdiplus::Font* fontDevice_ = nullptr;
    Gdiplus::Font* fontSub_ = nullptr;
    Gdiplus::Font* fontBadge_ = nullptr;
    Gdiplus::Font* fontPercent_ = nullptr;
    Gdiplus::Font* fontBtn_ = nullptr;
    Gdiplus::Bitmap* backBmp_ = nullptr;
    int backBmpW_ = 0;
    int backBmpH_ = 0;

    // 核心音频 & 蓝牙连接
    bt_audio::BtAudioConnection btAudio_;
    audio::BtVolumeControl btVolume_;
};

} // namespace win

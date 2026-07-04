#pragma once
// window.h - 主窗口实现
#include "app.h"
#include "bluetooth.h"
#include "audio.h"
#include <commctrl.h>

namespace win {

class MainWindow {
public:
    MainWindow();
    ~MainWindow();

    bool Create();
    void Show(int cmdShow);
    int MessageLoop();

    // 窗口过程回调
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

private:
    // 控件 ID
    enum : int {
        IDC_DEVICE_LIST = 1001,
        IDC_VOLUME_LABEL,
        IDC_VOLUME_SLIDER,
        IDC_VOLUME_VALUE,
        IDC_BTN_START,
        IDC_BTN_STOP,
        IDC_BTN_REFRESH,
        IDC_STATUSBAR,
        IDC_LOG_PANEL,
        IDC_LOG_LABEL,
        IDC_BTN_CLEAR_LOG,
    };

    void OnCreate();
    void OnDestroy();
    void OnDeviceFound(app::BluetoothDevice* d);
    void OnScanDone();
    void OnConnChanged(UINT state, const std::wstring& addr);
    void OnAudioStateChanged(UINT active);
    void OnStart();
    void OnStop();
    void OnRefresh();
    void OnVolumeChanged(int pos);
    void OnLog(const std::wstring& msg);
    void OnClearLog();
    void UpdateDeviceList();
    void UpdateStatus(const std::wstring& text);
    void UpdateButtons();
    void AppendLog(const std::wstring& msg);

    HWND hwnd_ = nullptr;
    HWND hList_ = nullptr;
    HWND hSlider_ = nullptr;
    HWND hVolLabel_ = nullptr;
    HWND hVolValue_ = nullptr;
    HWND hStart_ = nullptr;
    HWND hStop_ = nullptr;
    HWND hRefresh_ = nullptr;
    HWND hStatus_ = nullptr;
    HWND hLogLabel_ = nullptr;
    HWND hLogPanel_ = nullptr;
    HWND hClearLog_ = nullptr;

    bt::BluetoothManager btMgr_;
    audio::AudioSessionManager audioMgr_;

    std::vector<app::BluetoothDevice> devices_;
    std::wstring connectedAddr_;
    bool connecting_ = false;

    HFONT hFont_ = nullptr;
};

} // namespace win

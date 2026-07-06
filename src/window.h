#pragma once
// window.h - 主窗口实现
#include "app.h"
#include "audio.h"
#include "bt_audio.h"
#include <commctrl.h>
#include <vector>

namespace win {

class MainWindow {
public:
    MainWindow();
    ~MainWindow();

    bool Create();
    void Show(int cmdShow);
    int MessageLoop();

    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

private:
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
        IDC_AUDIO_OUTPUT_COMBO,
    };

    void OnCreate();
    void OnDestroy();
    void OnStart();
    void OnStop();
    void OnRefresh();
    void OnVolumeChanged(int pos);
    void OnLog(const std::wstring& msg);
    void OnClearLog();
    void OnAudioOutputChanged(int sel);
    void LoadAudioOutputDevices();
    void UpdateDeviceList();
    void UpdateStatus(const std::wstring& text);
    void UpdateButtons();
    void AppendLog(const std::wstring& msg);
    void RefreshDevices();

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
    HWND hAudioOutputCombo_ = nullptr;

    audio::AudioPlayer audioPlayer_;
    audio::BtVolumeControl btVolume_;
    bt_audio::BtAudioConnection btAudio_;

    std::vector<bt_audio::BtAudioDevice> devices_;
    std::vector<audio::AudioDeviceInfo> audioDevices_;
    bool connecting_ = false;
    bool refreshing_ = false;

    HFONT hFont_ = nullptr;
};

} // namespace win

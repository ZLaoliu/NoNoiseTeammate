#include "audio.h"
#include <propvarutil.h>
#include <chrono>

// PKEY_Device_FriendlyName 定义（避免依赖 functiondiscoverykeys.h）
static const PROPERTYKEY PKEY_Device_FriendlyName_Local = {
    { 0xa45c254e, 0xdf1c, 0x4efd,
        { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 2 };
#define PKEY_Device_FriendlyName PKEY_Device_FriendlyName_Local

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "avrt.lib")

namespace audio {

AudioSessionManager::AudioSessionManager() {}

AudioSessionManager::~AudioSessionManager() {
    Stop();
}

bool AudioSessionManager::Init() {
    // COM 已在主线程初始化
    return true;
}

bool AudioSessionManager::Start(HWND notifyWnd) {
    if (running_) return true;
    running_ = true;
    if (th_.joinable()) th_.join();
    th_ = std::thread([this, notifyWnd]() { WatchThread(notifyWnd); });
    return true;
}

void AudioSessionManager::Stop() {
    running_ = false;
    if (th_.joinable()) th_.join();
    std::lock_guard<std::mutex> lk(mtx_);
    if (simpleVol_) { simpleVol_->Release(); simpleVol_ = nullptr; }
    if (a2dpSession_) { a2dpSession_->Release(); a2dpSession_ = nullptr; }
    if (sessionEnum_) { sessionEnum_->Release(); sessionEnum_ = nullptr; }
    if (sessionMgr_) { sessionMgr_->Release(); sessionMgr_ = nullptr; }
    hasStream_ = false;
}

bool AudioSessionManager::RefreshSession() {
    std::lock_guard<std::mutex> lk(mtx_);

    // 释放旧引用
    if (simpleVol_) { simpleVol_->Release(); simpleVol_ = nullptr; }
    if (a2dpSession_) { a2dpSession_->Release(); a2dpSession_ = nullptr; }
    if (sessionEnum_) { sessionEnum_->Release(); sessionEnum_ = nullptr; }
    if (sessionMgr_) { sessionMgr_->Release(); sessionMgr_ = nullptr; }

    IMMDeviceEnumerator* devEnum = nullptr;
    IMMDevice* dev = nullptr;
    IAudioSessionManager2* mgr = nullptr;
    IAudioSessionEnumerator* en = nullptr;
    IPropertyStore* props = nullptr;
    std::wstring devName;

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, IID_PPV_ARGS(&devEnum));
    if (FAILED(hr)) {
        app::Log(L"[Audio] 创建设备枚举器失败: 0x%08X", hr);
        goto fail;
    }

    hr = devEnum->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    if (FAILED(hr)) {
        app::Log(L"[Audio] 获取默认渲染端点失败: 0x%08X", hr);
        goto fail;
    }

    // 获取设备名，便于诊断
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR) {
            devName = pv.pwszVal;
        }
        PropVariantClear(&pv);
        props->Release();
        props = nullptr;
    }
    app::Log(L"[Audio] 默认渲染设备: %s", devName.c_str());

    hr = dev->Activate(__uuidof(IAudioSessionManager2),
        CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&mgr));
    if (FAILED(hr)) {
        app::Log(L"[Audio] 激活 SessionManager2 失败: 0x%08X", hr);
        goto fail;
    }

    hr = mgr->GetSessionEnumerator(&en);
    if (FAILED(hr)) {
        app::Log(L"[Audio] 获取会话枚举器失败: 0x%08X", hr);
        goto fail;
    }

    sessionMgr_ = mgr;
    sessionEnum_ = en;

    {
        int count = 0;
        en->GetCount(&count);
        app::Log(L"[Audio] 共 %d 个会话", count);
        for (int i = 0; i < count; i++) {
            IAudioSessionControl* ctrl = nullptr;
            IAudioSessionControl2* ctrl2 = nullptr;
            ISimpleAudioVolume* vol = nullptr;
            DWORD pid = 0;
            en->GetSession(i, &ctrl);
            ctrl->QueryInterface(IID_PPV_ARGS(&ctrl2));
            ctrl2->GetProcessId(&pid);
            AudioSessionState st = AudioSessionStateInactive;
            ctrl2->GetState(&st);
            const wchar_t* stateStr = L"Unknown";
            if (st == AudioSessionStateActive) stateStr = L"Active";
            else if (st == AudioSessionStateInactive) stateStr = L"Inactive";
            else if (st == AudioSessionStateExpired) stateStr = L"Expired";
            app::Log(L"[Audio]   会话[%d] pid=%lu state=%s", i, pid, stateStr);

            // A2DP 流通常由系统进程（svchost）提供，pid==0 表示系统会话
            // 但很多情况下 Bluetooth 音频流可能由 audiodg.exe 托管
            if (pid == 0 && st == AudioSessionStateActive) {
                ctrl2->QueryInterface(IID_PPV_ARGS(&vol));
                if (vol) {
                    a2dpSession_ = ctrl2;
                    simpleVol_ = vol;
                    ctrl->Release();
                    ctrl2->AddRef();
                    hasStream_ = true;
                    dev->Release();
                    devEnum->Release();
                    app::Log(L"[Audio] 已绑定 A2DP 系统音频会话");
                    simpleVol_->SetMasterVolume(volume_, nullptr);
                    return true;
                }
            }
            if (ctrl2) ctrl2->Release();
            if (ctrl) ctrl->Release();
        }
    }

fail:
    hasStream_ = false;
    if (dev) dev->Release();
    if (devEnum) devEnum->Release();
    return false;
}

void AudioSessionManager::WatchThread(HWND wnd) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    app::Log(L"[Audio] 监听线程启动");

    int logThrottle = 0;
    while (running_) {
        bool ok = RefreshSession();
        bool prev = hasStream_;
        if (ok != prev && wnd) {
            PostMessage(wnd, app::WM_AUDIO_STATE_CHANGED,
                ok ? 1 : 0, 0);
        }
        // 每秒检测一次；未找到流时降低日志频率（每 5 秒一次）
        for (int i = 0; i < 10 && running_; i++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (++logThrottle >= 5 && !ok) {
            logThrottle = 0;
            app::Log(L"[Audio] 仍在等待 A2DP 音频流...");
        }
    }

    app::Log(L"[Audio] 监听线程退出");
    CoUninitialize();
}

bool AudioSessionManager::SetVolume(float v) {
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    volume_ = v;
    std::lock_guard<std::mutex> lk(mtx_);
    if (!simpleVol_) return false;
    HRESULT hr = simpleVol_->SetMasterVolume(v, nullptr);
    return SUCCEEDED(hr);
}

float AudioSessionManager::GetVolume() {
    std::lock_guard<std::mutex> lk(mtx_);
    if (!simpleVol_) return volume_;
    float v = 0;
    if (SUCCEEDED(simpleVol_->GetMasterVolume(&v))) return v;
    return volume_;
}

} // namespace audio

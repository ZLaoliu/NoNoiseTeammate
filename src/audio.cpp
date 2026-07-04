#include "audio.h"
#include <propvarutil.h>
#include <chrono>
#include <cwctype>

// PKEY_Device_FriendlyName (pid=14, 不是2!)
static const PROPERTYKEY PKEY_DevFriendlyName = {
    { 0xa45c254e, 0xdf1c, 0x4efd,
        { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14 };

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "avrt.lib")

namespace audio {

static std::wstring GetDeviceName(IMMDevice* dev) {
    IPropertyStore* props = nullptr;
    std::wstring name;
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(props->GetValue(PKEY_DevFriendlyName, &pv)) && pv.vt == VT_LPWSTR) {
            name = pv.pwszVal;
        }
        PropVariantClear(&pv);
        props->Release();
    }
    return name;
}

static std::wstring GetDeviceId(IMMDevice* dev) {
    LPWSTR id = nullptr;
    std::wstring s;
    if (SUCCEEDED(dev->GetId(&id)) && id) {
        s = id;
        CoTaskMemFree(id);
    }
    return s;
}

static bool IsBluetoothName(const std::wstring& name) {
    std::wstring lower;
    for (wchar_t c : name) lower += towlower(c);
    const wchar_t* kws[] = {
        L"蓝牙", L"bluetooth", L"a2dp",
        L"耳机", L"headphone", L"headset",
        L"立体声", L"stereo", L"hands-free",
        L"hands free", L"sink", L"audio",
        nullptr
    };
    for (int i = 0; kws[i]; i++) {
        if (lower.find(kws[i]) != std::wstring::npos) return true;
    }
    return false;
}

AudioSessionManager::AudioSessionManager() {}

AudioSessionManager::~AudioSessionManager() {
    Stop();
}

bool AudioSessionManager::Init() {
    return true;
}

bool AudioSessionManager::Start(HWND notifyWnd) {
    if (running_) return true;
    running_ = true;
    notifyWnd_ = notifyWnd;
    if (th_.joinable()) th_.join();
    th_ = std::thread([this, notifyWnd]() { WatchThread(notifyWnd); });
    return true;
}

void AudioSessionManager::Stop() {
    running_ = false;
    if (th_.joinable()) th_.join();
    ReleaseStream();
    hasStream_ = false;
}

void AudioSessionManager::ReleaseStream() {
    if (simpleVol_) { simpleVol_->Release(); simpleVol_ = nullptr; }
    if (session_) { session_->Release(); session_ = nullptr; }
    currentEndpointId_.clear();
    currentEndpointName_.clear();
}

bool AudioSessionManager::FindA2dpStream() {
    IMMDeviceEnumerator* devEnum = nullptr;
    IMMDeviceCollection* col = nullptr;
    bool found = false;

    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, IID_PPV_ARGS(&devEnum));
    if (FAILED(hr)) return false;

    hr = devEnum->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col);
    if (FAILED(hr)) {
        devEnum->Release();
        return false;
    }

    UINT count = 0;
    col->GetCount(&count);

    // 检测端点数量变化
    if ((int)count != lastEndpointCount_) {
        app::Log(L"[Audio] 渲染端点变化: %d 个活跃", count);
        // 打印所有端点名称和 ID，方便诊断
        for (UINT j = 0; j < count; j++) {
            IMMDevice* d = nullptr;
            if (SUCCEEDED(col->Item(j, &d)) && d) {
                std::wstring n = GetDeviceName(d);
                std::wstring id = GetDeviceId(d);
                app::Log(L"[Audio]   渲染[%d]: %s", j, n.c_str());
                // ID 里通常包含设备类型信息
                if (id.find(L"BTH") != std::wstring::npos ||
                    id.find(L"bth") != std::wstring::npos ||
                    id.find(L"Bluetooth") != std::wstring::npos) {
                    app::Log(L"[Audio]     ID(含蓝牙关键字): %s", id.c_str());
                }
                d->Release();
            }
        }
        lastEndpointCount_ = count;
    }

    std::wstring btId, btName;
    ISimpleAudioVolume* btVol = nullptr;
    IAudioSessionControl2* btSess = nullptr;

    // 第一轮：找蓝牙端点的活跃会话
    for (UINT i = 0; i < count && !found; i++) {
        IMMDevice* dev = nullptr;
        if (FAILED(col->Item(i, &dev)) || !dev) continue;
        std::wstring name = GetDeviceName(dev);
        if (!IsBluetoothName(name)) { dev->Release(); continue; }

        std::wstring id = GetDeviceId(dev);

        IAudioSessionManager2* mgr = nullptr;
        hr = dev->Activate(__uuidof(IAudioSessionManager2),
            CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&mgr));
        if (FAILED(hr) || !mgr) { dev->Release(); continue; }

        IAudioSessionEnumerator* en = nullptr;
        if (SUCCEEDED(mgr->GetSessionEnumerator(&en)) && en) {
            int sessCount = 0;
            en->GetCount(&sessCount);
            for (int j = 0; j < sessCount; j++) {
                IAudioSessionControl* ctrl = nullptr;
                IAudioSessionControl2* ctrl2 = nullptr;
                en->GetSession(j, &ctrl);
                if (ctrl && SUCCEEDED(ctrl->QueryInterface(IID_PPV_ARGS(&ctrl2))) && ctrl2) {
                    AudioSessionState st = AudioSessionStateInactive;
                    ctrl2->GetState(&st);
                    if (st == AudioSessionStateActive) {
                        ISimpleAudioVolume* vol = nullptr;
                        if (SUCCEEDED(ctrl2->QueryInterface(IID_PPV_ARGS(&vol))) && vol) {
                            if (lastEndpointCount_ != (int)count) {
                                app::Log(L"[Audio] 发现蓝牙端点: %s (活跃)", name.c_str());
                            }
                            btId = id;
                            btName = name;
                            btVol = vol;
                            btSess = ctrl2;
                            ctrl2->AddRef();
                            ctrl->Release();
                            ctrl2->Release();
                            en->Release();
                            mgr->Release();
                            dev->Release();
                            found = true;
                            goto found_exit;
                        }
                        if (vol) vol->Release();
                    }
                }
                if (ctrl2) ctrl2->Release();
                if (ctrl) ctrl->Release();
            }
            en->Release();
        }
        if (lastEndpointCount_ != (int)count) {
            app::Log(L"[Audio] 发现蓝牙端点: %s (无活跃会话)", name.c_str());
        }
        mgr->Release();
        dev->Release();
    }
found_exit:

    col->Release();
    devEnum->Release();

    if (found) {
        std::lock_guard<std::mutex> lk(mtx_);
        ReleaseStream();
        currentEndpointId_ = btId;
        currentEndpointName_ = btName;
        simpleVol_ = btVol;
        session_ = btSess;
        hasStream_ = true;
        simpleVol_->SetMasterVolume(volume_, nullptr);
    }

    return found;
}

void AudioSessionManager::WatchThread(HWND wnd) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    app::Log(L"[Audio] 监听线程启动");

    int idleTick = 0;
    while (running_) {
        bool wasActive = hasStream_;

        if (wasActive) {
            // 已绑定流：检查会话是否还活着
            std::lock_guard<std::mutex> lk(mtx_);
            AudioSessionState st = AudioSessionStateExpired;
            if (session_ && SUCCEEDED(session_->GetState(&st))) {
                if (st != AudioSessionStateActive) {
                    app::Log(L"[Audio] 音频流已断开 (%s)",
                        currentEndpointName_.c_str());
                    ReleaseStream();
                    hasStream_ = false;
                }
            } else {
                app::Log(L"[Audio] 音频流会话失效");
                ReleaseStream();
                hasStream_ = false;
            }
        }

        if (!hasStream_) {
            // 未绑定：查找新的 A2DP 流
            FindA2dpStream();
        }

        bool nowActive = hasStream_;
        if (wasActive != nowActive && wnd) {
            PostMessage(wnd, app::WM_AUDIO_STATE_CHANGED,
                nowActive ? 1 : 0, 0);
            if (nowActive) {
                std::lock_guard<std::mutex> lk(mtx_);
                app::Log(L"[Audio] 已绑定音频流: %s", currentEndpointName_.c_str());
            }
        }

        // 活跃时 1 秒检查一次，不活跃时 2 秒检查一次
        int sleepMs = nowActive ? 1000 : 2000;
        for (int i = 0; i < sleepMs / 100 && running_; i++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }

        // 不活跃时每 20 秒打印一次等待日志（不刷屏）
        if (!nowActive) {
            if (++idleTick >= 10) {
                idleTick = 0;
                app::Log(L"[Audio] 等待 A2DP 音频流...");
            }
        } else {
            idleTick = 0;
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
    return SUCCEEDED(simpleVol_->SetMasterVolume(v, nullptr));
}

float AudioSessionManager::GetVolume() {
    std::lock_guard<std::mutex> lk(mtx_);
    if (!simpleVol_) return volume_;
    float v = 0;
    if (SUCCEEDED(simpleVol_->GetMasterVolume(&v))) return v;
    return volume_;
}

std::wstring AudioSessionManager::GetEndpointName() {
    std::lock_guard<std::mutex> lk(mtx_);
    return currentEndpointName_;
}

} // namespace audio

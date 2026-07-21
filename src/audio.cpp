// audio.cpp - 蓝牙音频音量控制（WASAPI）
// 仅保留真正被使用的 BtVolumeControl：绑定到蓝牙音频会话/端点并独立控制其音量。
#include "audio.h"
#include <propvarutil.h>
#include <functiondiscoverykeys_devpkey.h>
#include <vector>

namespace audio {

BtVolumeControl::BtVolumeControl() {}
BtVolumeControl::~BtVolumeControl() { Release(); }

void BtVolumeControl::Release() {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    if (sessionVolume_) { sessionVolume_->Release(); sessionVolume_ = nullptr; }
    if (sessionControl_) { sessionControl_->Release(); sessionControl_ = nullptr; }
    if (endpointVolume_) { endpointVolume_->Release(); endpointVolume_ = nullptr; }
    if (enumerator_) { enumerator_->Release(); enumerator_ = nullptr; }
}

bool BtVolumeControl::BindToDevice(const std::wstring& deviceName, const std::wstring& btAddr) {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    lastDeviceName_ = deviceName;
    Release();
    // 首选：名字匹配的蓝牙会话音量（最贴近“仅手机音频”）。
    // 连接成功瞬间会话常处于 Inactive，但其 ISimpleAudioVolume 在变活跃后生效，故不限状态直接绑定。
    if (FindSession()) return true;
    // 次选：蓝牙渲染端点音量。
    return FindEndpoint(deviceName, btAddr);
}

bool BtVolumeControl::FindSession() {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    IMMDeviceEnumerator* en = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en);
    if (FAILED(hr) || !en) return false;

    std::wstring keyword;
    if (!lastDeviceName_.empty()) {
        keyword = lastDeviceName_;
        for (auto& c : keyword) c = towlower(c);
        size_t spacePos = keyword.find(L' ');
        if (spacePos != std::wstring::npos) keyword = keyword.substr(0, spacePos);
    }

    IMMDeviceCollection* collection = nullptr;
    hr = en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (SUCCEEDED(hr) && collection) {
        UINT devCount = 0;
        collection->GetCount(&devCount);
        for (UINT devIdx = 0; devIdx < devCount; devIdx++) {
            IMMDevice* dev = nullptr;
            if (FAILED(collection->Item(devIdx, &dev))) continue;
            IAudioSessionManager2* mgr2 = nullptr;
            hr = dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr2);
            if (SUCCEEDED(hr) && mgr2) {
                IAudioSessionEnumerator* enumSessions = nullptr;
                hr = mgr2->GetSessionEnumerator(&enumSessions);
                if (SUCCEEDED(hr) && enumSessions) {
                    int count = 0;
                    enumSessions->GetCount(&count);
                    for (int i = 0; i < count; i++) {
                        IAudioSessionControl* ctrl = nullptr;
                        if (FAILED(enumSessions->GetSession(i, &ctrl))) continue;
                        IAudioSessionControl2* ctrl2 = nullptr;
                        hr = ctrl->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&ctrl2);
                        if (SUCCEEDED(hr) && ctrl2) {
                            DWORD pid = 0;
                            ctrl2->GetProcessId(&pid);
                            LPWSTR displayName = nullptr;
                            ctrl2->GetDisplayName(&displayName);
                            AudioSessionState state = AudioSessionStateInactive;
                            ctrl2->GetState(&state);
                            std::wstring nameLower;
                            if (displayName) {
                                nameLower = displayName;
                                for (auto& c : nameLower) c = towlower(c);
                            }
                            bool isBtSession = false;
                            if (nameLower.find(L"a2dp") != std::wstring::npos ||
                                nameLower.find(L"bluetooth") != std::wstring::npos ||
                                nameLower.find(L"蓝牙") != std::wstring::npos ||
                                nameLower.find(L"snk") != std::wstring::npos ||
                                nameLower.find(L"不吵队友") != std::wstring::npos) {
                                isBtSession = true;
                            }
                            if (!isBtSession && !keyword.empty()) {
                                if (nameLower.find(keyword) != std::wstring::npos) isBtSession = true;
                            }
                            // 只要名字匹配蓝牙（不限 state），其 ISimpleAudioVolume 在会话变活跃后生效。
                            if (isBtSession) {
                                ISimpleAudioVolume* sav = nullptr;
                                hr = ctrl2->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&sav);
                                if (SUCCEEDED(hr) && sav) {
                                    sessionVolume_ = sav;
                                    ctrl->AddRef();
                                    sessionControl_ = ctrl;
                                    sessionControl_->SetDisplayName(L"不吵队友", nullptr);
                                    LPWSTR devId = nullptr;
                                    dev->GetId(&devId);
                                    if (devId) CoTaskMemFree(devId);
                                    if (displayName) CoTaskMemFree(displayName);
                                    ctrl2->Release();
                                    ctrl->Release();
                                    enumSessions->Release();
                                    mgr2->Release();
                                    dev->Release();
                                    collection->Release();
                                    en->Release();
                                    return true;
                                }
                            }
                            if (displayName) CoTaskMemFree(displayName);
                            ctrl2->Release();
                        }
                        ctrl->Release();
                    }
                    enumSessions->Release();
                }
                mgr2->Release();
            }
            dev->Release();
        }
        collection->Release();
    }
    en->Release();
    return false;
}

bool BtVolumeControl::FindEndpoint(const std::wstring& deviceName, const std::wstring& btAddr) {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    Release();
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&enumerator_);
    if (FAILED(hr) || !enumerator_) return false;
    IMMDeviceCollection* collection = nullptr;
    hr = enumerator_->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr) || !collection) return false;
    UINT count = 0;
    collection->GetCount(&count);

    std::wstring devNameLower = deviceName;
    for (auto& c : devNameLower) c = towlower(c);
    std::wstring addrNoColon;
    for (wchar_t c : btAddr) if (c != L':') addrNoColon += towlower(c);
    std::wstring keyword;
    size_t spacePos = devNameLower.find(L' ');
    if (spacePos != std::wstring::npos) keyword = devNameLower.substr(0, spacePos);
    else keyword = devNameLower;

    bool found = false;
    for (UINT i = 0; i < count; i++) {
        IMMDevice* dev = nullptr;
        if (FAILED(collection->Item(i, &dev))) continue;
        LPWSTR devIdStr = nullptr;
        hr = dev->GetId(&devIdStr);
        std::wstring deviceId;
        if (SUCCEEDED(hr) && devIdStr) {
            deviceId = devIdStr;
            CoTaskMemFree(devIdStr);
        }
        IPropertyStore* props = nullptr;
        if (FAILED(dev->OpenPropertyStore(STGM_READ, &props))) { dev->Release(); continue; }
        PROPVARIANT pv;
        PropVariantInit(&pv);
        std::wstring friendlyName;
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR) {
            friendlyName = pv.pwszVal;
        }
        PropVariantClear(&pv);
        props->Release();

        std::wstring nameLower = friendlyName;
        for (auto& c : nameLower) c = towlower(c);
        std::wstring idLower = deviceId;
        for (auto& c : idLower) c = towlower(c);

        bool match = false;
        if (idLower.find(L"bthenum") != std::wstring::npos) match = true;
        if (!match && !keyword.empty() && nameLower.find(keyword) != std::wstring::npos) match = true;
        if (!match) {
            if (nameLower.find(L"蓝牙") != std::wstring::npos ||
                nameLower.find(L"bluetooth") != std::wstring::npos ||
                nameLower.find(L"a2dp") != std::wstring::npos ||
                nameLower.find(L"sink") != std::wstring::npos) {
                if (!keyword.empty() && nameLower.find(keyword) != std::wstring::npos) match = true;
            }
        }
        if (!match && !addrNoColon.empty()) {
            if (idLower.find(addrNoColon) != std::wstring::npos) match = true;
        }

        if (match) {
            hr = dev->Activate(__uuidof(IAudioEndpointVolume),
                CLSCTX_ALL, nullptr, (void**)&endpointVolume_);
            if (SUCCEEDED(hr) && endpointVolume_) {
                found = true;
                dev->Release();
                break;
            }
        }
        dev->Release();
    }
    collection->Release();
    return found;
}

bool BtVolumeControl::SetVolume(float v) {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    if (sessionVolume_) {
        HRESULT hr = sessionVolume_->SetMasterVolume(v, nullptr);
        return SUCCEEDED(hr);
    }
    if (endpointVolume_) {
        HRESULT hr = endpointVolume_->SetMasterVolumeLevelScalar(v, nullptr);
        return SUCCEEDED(hr);
    }
    return false;
}

float BtVolumeControl::GetVolume() {
    std::lock_guard<std::recursive_mutex> lk(mtx_);
    if (sessionVolume_) {
        float v = 0;
        sessionVolume_->GetMasterVolume(&v);
        return v;
    }
    if (endpointVolume_) {
        float v = 0;
        endpointVolume_->GetMasterVolumeLevelScalar(&v);
        return v;
    }
    return 0;
}

} // namespace audio

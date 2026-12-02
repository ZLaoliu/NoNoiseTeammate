// audio.cpp - 蓝牙 A2DP 直采转发引擎实现（WASAPI Capture -> Render + 独立会话音量）
#include "audio.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <functiondiscoverykeys_devpkey.h>
#include <cwctype>
#include <cmath>
#include <cstring>
#include <vector>
#include <algorithm>

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

namespace audio {

namespace {

const GUID kSubTypeIeeeFloat =
    { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
const GUID kSubTypePcm =
    { 0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

// PKEY_Device_FriendlyName = {a45c254e-df1c-4efd-8020-67d146a850e0}, 14
const PROPERTYKEY kPKeyFriendlyName = {
    { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14
};

std::wstring ToLower(std::wstring s) {
    for (auto& c : s) c = towlower(c);
    return s;
}

std::wstring StripMacColonsLower(const std::wstring& mac) {
    std::wstring out;
    out.reserve(12);
    for (wchar_t c : mac) {
        if (c != L':' && c != L'-' && c != L' ') out += towlower(c);
    }
    return out;
}

std::wstring RegQueryStringValue(HKEY hk, const wchar_t* valueName) {
    DWORD type = 0, bytes = 0;
    if (RegQueryValueExW(hk, valueName, nullptr, &type, nullptr, &bytes) != ERROR_SUCCESS ||
        type != REG_SZ || bytes < sizeof(wchar_t) || bytes > 32768) {
        return L"";
    }
    const size_t chars = (bytes + sizeof(wchar_t) - 1) / sizeof(wchar_t);
    std::wstring val(chars, L'\0');
    DWORD bufBytes = static_cast<DWORD>(chars * sizeof(wchar_t));
    if (RegQueryValueExW(hk, valueName, nullptr, &type,
                         reinterpret_cast<BYTE*>(val.data()), &bufBytes) != ERROR_SUCCESS) {
        return L"";
    }
    while (!val.empty() && val.back() == L'\0') val.pop_back();
    return val;
}

std::wstring GetEndpointFriendlyName(IMMDevice* dev) {
    if (!dev) return L"";
    IPropertyStore* props = nullptr;
    std::wstring name;
    if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(props->GetValue(kPKeyFriendlyName, &pv)) &&
            pv.vt == VT_LPWSTR && pv.pwszVal) {
            name = pv.pwszVal;
        }
        PropVariantClear(&pv);
        props->Release();
    }
    return name;
}

std::wstring GetDefaultMultimediaRenderName(IMMDeviceEnumerator* en) {
    IMMDevice* dev = nullptr;
    std::wstring out;
    if (en && SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eMultimedia, &dev)) && dev) {
        out = GetEndpointFriendlyName(dev);
        dev->Release();
    }
    return out;
}

// 查找与目标蓝牙设备对应的 A2DP SNK 采集端点（Windows EnumAudioEndpoints 会隐藏 A2DP SNK，须直接查注册表+GetDevice）
std::wstring FindA2dpCaptureEndpointId(IMMDeviceEnumerator* en,
                                       const std::wstring& deviceName,
                                       const std::wstring& btAddr) {
    if (!en) return L"";
    HKEY hCapRoot = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
                      L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Capture",
                      0, KEY_READ, &hCapRoot) != ERROR_SUCCESS) {
        return L"";
    }

    const std::wstring macLower = StripMacColonsLower(btAddr);
    const std::wstring devNameLower = ToLower(deviceName);

    struct Candidate {
        std::wstring id;
        int score = 0;
    };
    std::vector<Candidate> candidates;

    for (DWORD idx = 0;; ++idx) {
        wchar_t subName[256] = {};
        DWORD subLen = 256;
        LSTATUS rc = RegEnumKeyExW(hCapRoot, idx, subName, &subLen,
                                   nullptr, nullptr, nullptr, nullptr);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc != ERROR_SUCCESS) continue;

        std::wstring propsPath = std::wstring(subName) + L"\\Properties";
        HKEY hProps = nullptr;
        if (RegOpenKeyExW(hCapRoot, propsPath.c_str(), 0, KEY_READ, &hProps) != ERROR_SUCCESS) {
            continue;
        }

        // {b3f8fa53-0004-438e-9003-51a46e139bfc},2 = 设备 PnP 实例路径 (含 BTHENUM\{0000110A...} 与 MAC)
        // {b3f8fa53-0004-438e-9003-51a46e139bfc},6 = 设备显示名称 (如 "iQOO 3 A2DP SNK")
        std::wstring pnpPath = ToLower(RegQueryStringValue(hProps, L"{b3f8fa53-0004-438e-9003-51a46e139bfc},2"));
        std::wstring epDesc  = ToLower(RegQueryStringValue(hProps, L"{b3f8fa53-0004-438e-9003-51a46e139bfc},6"));
        std::wstring epType  = ToLower(RegQueryStringValue(hProps, L"{a45c254e-df1c-4efd-8020-67d146a850e0},2"));
        RegCloseKey(hProps);

        // 排除 Hands-Free (HFP) 通话端点，只要 A2DP SNK
        if (pnpPath.find(L"bthhfenum") != std::wstring::npos) continue;

        int score = 0;
        bool isA2dp = (pnpPath.find(L"0000110a") != std::wstring::npos) ||
                      (epDesc.find(L"a2dp") != std::wstring::npos);
        if (!isA2dp) continue;

        // 当已知目标蓝牙 MAC 时，严格要求 PnP 路径包含该 MAC，避免同名/前缀相似手机误匹配
        bool macMatched = (!macLower.empty() && pnpPath.find(macLower) != std::wstring::npos);
        if (!macLower.empty() && !macMatched) continue;
        if (macMatched) score += 100;

        if (!devNameLower.empty() && epDesc.find(devNameLower) != std::wstring::npos) {
            score += 40;
        }
        if (epType.find(L"麦克风") != std::wstring::npos || epDesc.find(L"snk") != std::wstring::npos) {
            score += 10;
        }
        if (score >= 40) {
            candidates.push_back({ L"{0.0.1.00000000}." + std::wstring(subName), score });
        }
    }
    RegCloseKey(hCapRoot);

    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) { return a.score > b.score; });

    for (const auto& c : candidates) {
        IMMDevice* dev = nullptr;
        if (SUCCEEDED(en->GetDevice(c.id.c_str(), &dev)) && dev) {
            DWORD st = 0;
            dev->GetState(&st);
            dev->Release();
            if (st == DEVICE_STATE_ACTIVE) {
                return c.id;
            }
        }
    }
    return L"";
}

class EndpointNotifier final : public IMMNotificationClient {
public:
    explicit EndpointNotifier(HANDLE wakeEvt) {
        if (wakeEvt) {
            DuplicateHandle(GetCurrentProcess(), wakeEvt, GetCurrentProcess(),
                            &wakeEvt_, 0, FALSE, DUPLICATE_SAME_ACCESS);
        }
    }

    bool ConsumeCapReset() { return capFlag_.exchange(false); }
    bool ConsumeRenReset() { return renFlag_.exchange(false); }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&refCount_));
    }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&refCount_);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        static const IID kIID_Notify =
            { 0x7991EEC9, 0x7E89, 0x4D85, { 0x83, 0x90, 0x6C, 0x70, 0x3C, 0xEC, 0x60, 0xC0 } };
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, kIID_Notify)) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override {
        capFlag_.store(true);
        renFlag_.store(true);
        if (wakeEvt_) SetEvent(wakeEvt_);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override {
        capFlag_.store(true);
        if (wakeEvt_) SetEvent(wakeEvt_);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override {
        capFlag_.store(true);
        renFlag_.store(true);
        if (wakeEvt_) SetEvent(wakeEvt_);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && (role == eMultimedia || role == eConsole)) {
            renFlag_.store(true);
            if (wakeEvt_) SetEvent(wakeEvt_);
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
        return S_OK;
    }

private:
    ~EndpointNotifier() {
        if (wakeEvt_) {
            CloseHandle(wakeEvt_);
            wakeEvt_ = nullptr;
        }
    }
    LONG refCount_ = 1;
    std::atomic<bool> capFlag_{true};
    std::atomic<bool> renFlag_{true};
    HANDLE wakeEvt_ = nullptr;
};

// 简易立体声浮点环形缓冲区（用于解耦蓝牙采集节拍与声卡播放节拍）
class StereoRingBuffer {
public:
    void Reset(uint32_t capacityFrames) {
        data_.assign(static_cast<size_t>(capacityFrames) * 2, 0.0f);
        cap_ = capacityFrames;
        head_ = 0;
        tail_ = 0;
        count_ = 0;
    }

    void Clear() {
        head_ = 0;
        tail_ = 0;
        count_ = 0;
    }

    uint32_t Count() const { return count_; }
    uint32_t Capacity() const { return cap_; }

    void Push(const float* stereoFrames, uint32_t frames) {
        if (cap_ == 0 || frames == 0) return;
        // 如果输入超过容量，只保留末尾 cap_ 帧
        if (frames >= cap_) {
            stereoFrames += static_cast<size_t>(frames - cap_) * 2;
            frames = cap_;
            Clear();
        }
        // 溢出时挤掉最旧帧，防止延迟累积
        if (count_ + frames > cap_) {
            uint32_t drop = count_ + frames - cap_;
            DropOldest(drop);
        }
        uint32_t first = (std::min)(frames, cap_ - tail_);
        std::memcpy(&data_[static_cast<size_t>(tail_) * 2], stereoFrames,
                    static_cast<size_t>(first) * 2 * sizeof(float));
        if (frames > first) {
            std::memcpy(&data_[0], stereoFrames + static_cast<size_t>(first) * 2,
                        static_cast<size_t>(frames - first) * 2 * sizeof(float));
        }
        tail_ = (tail_ + frames) % cap_;
        count_ += frames;
    }

    void Pop(float* outStereo, uint32_t frames) {
        if (frames == 0 || frames > count_) return;
        uint32_t first = (std::min)(frames, cap_ - head_);
        std::memcpy(outStereo, &data_[static_cast<size_t>(head_) * 2],
                    static_cast<size_t>(first) * 2 * sizeof(float));
        if (frames > first) {
            std::memcpy(outStereo + static_cast<size_t>(first) * 2, &data_[0],
                        static_cast<size_t>(frames - first) * 2 * sizeof(float));
        }
        head_ = (head_ + frames) % cap_;
        count_ -= frames;
    }

    void DropOldest(uint32_t frames) {
        uint32_t d = (std::min)(frames, count_);
        head_ = (head_ + d) % cap_;
        count_ -= d;
    }

private:
    std::vector<float> data_;
    uint32_t cap_ = 0;
    uint32_t head_ = 0;
    uint32_t tail_ = 0;
    uint32_t count_ = 0;
};

struct SampleFormatInfo {
    bool isFloat = false;
    uint16_t channels = 2;
    uint16_t bitsPerSample = 32;
    uint32_t sampleRate = 44100;
    bool supported = false;
};

SampleFormatInfo InspectFormat(const WAVEFORMATEX* wfx) {
    SampleFormatInfo info;
    if (!wfx || wfx->nChannels == 0 || wfx->nSamplesPerSec == 0 ||
        wfx->wBitsPerSample == 0 || (wfx->wBitsPerSample % 8) != 0) {
        return info;
    }
    if (wfx->nBlockAlign != static_cast<WORD>(wfx->nChannels * (wfx->wBitsPerSample / 8))) {
        return info;
    }
    info.channels = wfx->nChannels;
    info.bitsPerSample = wfx->wBitsPerSample;
    info.sampleRate = wfx->nSamplesPerSec;

    if (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && wfx->wBitsPerSample == 32) {
        info.isFloat = true;
        info.supported = true;
    } else if (wfx->wFormatTag == WAVE_FORMAT_PCM &&
               (wfx->wBitsPerSample == 16 || wfx->wBitsPerSample == 24 || wfx->wBitsPerSample == 32)) {
        info.isFloat = false;
        info.supported = true;
    } else if (wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
               wfx->cbSize >= (sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))) {
        const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wfx);
        if (IsEqualGUID(ext->SubFormat, kSubTypeIeeeFloat) && wfx->wBitsPerSample == 32) {
            info.isFloat = true;
            info.supported = true;
        } else if (IsEqualGUID(ext->SubFormat, kSubTypePcm) &&
                   (wfx->wBitsPerSample == 16 || wfx->wBitsPerSample == 24 || wfx->wBitsPerSample == 32)) {
            info.isFloat = false;
            info.supported = true;
        }
    }
    return info;
}

float ConvertToStereoFloat(const BYTE* raw, uint32_t frames, const SampleFormatInfo& fmt,
                           std::vector<float>& outStereo) {
    outStereo.resize(static_cast<size_t>(frames) * 2);
    float peak = 0.0f;
    const uint16_t ch = fmt.channels;

    auto readSample = [&](uint32_t frameIdx, uint16_t c) -> float {
        const size_t sampleIdx = static_cast<size_t>(frameIdx) * ch + c;
        if (fmt.isFloat) {
            return reinterpret_cast<const float*>(raw)[sampleIdx];
        }
        if (fmt.bitsPerSample == 16) {
            return static_cast<float>(reinterpret_cast<const int16_t*>(raw)[sampleIdx]) / 32768.0f;
        }
        if (fmt.bitsPerSample == 24) {
            const BYTE* p = raw + sampleIdx * 3;
            uint32_t u = static_cast<uint32_t>(p[0]) |
                         (static_cast<uint32_t>(p[1]) << 8) |
                         (static_cast<uint32_t>(p[2]) << 16) |
                         ((p[2] & 0x80) ? 0xFF000000u : 0u);
            return static_cast<float>(static_cast<int32_t>(u)) / 8388608.0f;
        }
        return static_cast<float>(reinterpret_cast<const int32_t*>(raw)[sampleIdx]) / 2147483648.0f;
    };

    for (uint32_t i = 0; i < frames; ++i) {
        float l = readSample(i, 0);
        float r = (ch >= 2) ? readSample(i, 1) : l;
        outStereo[static_cast<size_t>(i) * 2 + 0] = l;
        outStereo[static_cast<size_t>(i) * 2 + 1] = r;
        float al = fabsf(l);
        float ar = fabsf(r);
        if (al > peak) peak = al;
        if (ar > peak) peak = ar;
    }
    return (std::min)(1.0f, peak);
}

std::wstring GetProcessBaseNameLower(DWORD pid) {
    if (pid == 0) return L"";
    HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hProc) return L"";
    wchar_t path[MAX_PATH] = {};
    DWORD len = MAX_PATH;
    std::wstring name;
    if (QueryFullProcessImageNameW(hProc, 0, path, &len) && len > 0) {
        std::wstring full(path, len);
        size_t pos = full.find_last_of(L"\\/");
        name = ToLower(pos != std::wstring::npos ? full.substr(pos + 1) : full);
    }
    CloseHandle(hProc);
    return name;
}

// 若系统自带 BridgeStream (svchost.exe) 也同时处于活动播放状态，则静音它以免出现双倍回声，停止时恢复
struct MutedBridge {
    ISimpleAudioVolume* vol = nullptr;
    IAudioSessionControl* ctrl = nullptr;
    std::wstring instId;
};

void MuteAnyActiveSvchostBridge(IMMDeviceEnumerator* en, std::vector<MutedBridge>& tracked) {
    if (!en) return;
    // 先清理已失效或不再活跃的追踪项，防止接口指针长期滞留
    for (auto it = tracked.begin(); it != tracked.end();) {
        AudioSessionState st = AudioSessionStateExpired;
        if (!it->ctrl || FAILED(it->ctrl->GetState(&st)) || st != AudioSessionStateActive) {
            if (it->vol) {
                it->vol->SetMute(FALSE, nullptr);
                it->vol->Release();
            }
            if (it->ctrl) it->ctrl->Release();
            it = tracked.erase(it);
        } else {
            ++it;
        }
    }

    IMMDeviceCollection* col = nullptr;
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) || !col) return;
    UINT count = 0;
    col->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        IMMDevice* dev = nullptr;
        if (FAILED(col->Item(i, &dev)) || !dev) continue;
        std::wstring devIdStr;
        LPWSTR rawDevId = nullptr;
        if (SUCCEEDED(dev->GetId(&rawDevId)) && rawDevId) {
            devIdStr = rawDevId;
            CoTaskMemFree(rawDevId);
        }

        IAudioSessionManager2* mgr = nullptr;
        if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(&mgr))) && mgr) {
            IAudioSessionEnumerator* se = nullptr;
            if (SUCCEEDED(mgr->GetSessionEnumerator(&se)) && se) {
                int sc = 0;
                se->GetCount(&sc);
                for (int j = 0; j < sc; ++j) {
                    IAudioSessionControl* ctrl = nullptr;
                    if (FAILED(se->GetSession(j, &ctrl)) || !ctrl) continue;
                    AudioSessionState st = AudioSessionStateInactive;
                    ctrl->GetState(&st);
                    if (st == AudioSessionStateActive) {
                        IAudioSessionControl2* ctrl2 = nullptr;
                        if (SUCCEEDED(ctrl->QueryInterface(__uuidof(IAudioSessionControl2),
                                                           reinterpret_cast<void**>(&ctrl2))) && ctrl2) {
                            DWORD pid = 0;
                            ctrl2->GetProcessId(&pid);
                            // 仅拦截非系统音效的非本进程 svchost 蓝牙桥接播放流（且带 A2DP/蓝牙特征或为独立音频桥接流）
                            bool isSysSounds = (ctrl2->IsSystemSoundsSession() == S_OK);
                            if (!isSysSounds && pid != 0 && pid != GetCurrentProcessId() &&
                                GetProcessBaseNameLower(pid) == L"svchost.exe") {
                                LPWSTR dispRaw = nullptr;
                                std::wstring disp;
                                if (SUCCEEDED(ctrl->GetDisplayName(&dispRaw)) && dispRaw) {
                                    disp = ToLower(dispRaw);
                                    CoTaskMemFree(dispRaw);
                                }
                                // Windows AudioPlaybackConnection 桥接会话一般无标题或含 a2dp/bluetooth/audio 关键字
                                bool looksLikeBridge = disp.empty() ||
                                    disp.find(L"a2dp") != std::wstring::npos ||
                                    disp.find(L"bluetooth") != std::wstring::npos ||
                                    disp.find(L"bth") != std::wstring::npos;
                                if (looksLikeBridge) {
                                    LPWSTR sid = nullptr;
                                    std::wstring instId;
                                    if (SUCCEEDED(ctrl2->GetSessionInstanceIdentifier(&sid)) && sid) {
                                        instId = sid;
                                        CoTaskMemFree(sid);
                                    }
                                    if (instId.empty()) {
                                        instId = devIdStr + L"#pid:" + std::to_wstring(pid);
                                    }
                                    bool already = false;
                                    for (const auto& t : tracked) {
                                        if (t.instId == instId) {
                                            already = true;
                                            break;
                                        }
                                    }
                                    if (!already) {
                                        ISimpleAudioVolume* sv = nullptr;
                                        if (SUCCEEDED(ctrl->QueryInterface(__uuidof(ISimpleAudioVolume),
                                                                           reinterpret_cast<void**>(&sv))) && sv) {
                                            BOOL muted = FALSE;
                                            sv->GetMute(&muted);
                                            if (!muted) {
                                                sv->SetMute(TRUE, nullptr);
                                                ctrl->AddRef();
                                                tracked.push_back({ sv, ctrl, instId });
                                            } else {
                                                sv->Release();
                                            }
                                        }
                                    }
                                }
                            }
                            ctrl2->Release();
                        }
                    }
                    ctrl->Release();
                }
                se->Release();
            }
            mgr->Release();
        }
        dev->Release();
    }
    col->Release();
}

void RestoreMutedSvchostBridges(std::vector<MutedBridge>& tracked) {
    for (auto& t : tracked) {
        if (t.vol) {
            t.vol->SetMute(FALSE, nullptr);
            t.vol->Release();
        }
        if (t.ctrl) t.ctrl->Release();
    }
    tracked.clear();
}

} // namespace

std::vector<RenderDevice> BtVolumeControl::EnumerateRenderDevices() {
    std::vector<RenderDevice> list;
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool shouldUninit = SUCCEEDED(hrCom);

    IMMDeviceEnumerator* en = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                 IID_PPV_ARGS(&en))) && en) {
        std::wstring defName = GetDefaultMultimediaRenderName(en);
        std::wstring defLabel = L"跟随系统默认输出";
        if (!defName.empty()) {
            defLabel += L" (" + defName + L")";
        }
        list.push_back({ L"", defLabel });

        IMMDeviceCollection* col = nullptr;
        if (SUCCEEDED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) && col) {
            UINT count = 0;
            col->GetCount(&count);
            for (UINT i = 0; i < count; ++i) {
                IMMDevice* dev = nullptr;
                if (FAILED(col->Item(i, &dev)) || !dev) continue;
                LPWSTR id = nullptr;
                if (SUCCEEDED(dev->GetId(&id)) && id) {
                    std::wstring fname = GetEndpointFriendlyName(dev);
                    if (fname.empty()) fname = id;
                    list.push_back({ id, fname });
                    CoTaskMemFree(id);
                }
                dev->Release();
            }
            col->Release();
        }
        en->Release();
    }

    if (shouldUninit) CoUninitialize();
    return list;
}

BtVolumeControl::BtVolumeControl() {
    wakeEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

BtVolumeControl::~BtVolumeControl() {
    Stop();
    if (wakeEvent_) {
        CloseHandle(wakeEvent_);
        wakeEvent_ = nullptr;
    }
}

void BtVolumeControl::SetStatusCallback(StatusCallback cb) {
    std::lock_guard<std::mutex> lk(cbMtx_);
    statusCb_ = std::move(cb);
}

void BtVolumeControl::NotifyStatus(app::AudioState st, bool bound, float peak) {
    StatusCallback cb;
    {
        std::lock_guard<std::mutex> lk(cbMtx_);
        cb = statusCb_;
    }
    if (cb) cb(st, bound, peak);
}

void BtVolumeControl::Start(const std::wstring& deviceName, const std::wstring& btAddr,
                            const std::wstring& targetRenderId,
                            float initialVolume, bool initialMuted) {
    Stop();
    targetVolume_.store((std::max)(0.0f, (std::min)(1.0f, initialVolume)));
    targetMuted_.store(initialMuted);
    {
        std::lock_guard<std::mutex> lk(targetMtx_);
        targetRenderId_ = targetRenderId;
    }
    dirty_.store(true);
    renderDirty_.store(false);
    sessionBound_.store(false);
    running_.store(true);
    if (wakeEvent_) ResetEvent(wakeEvent_);
    workerTh_ = std::thread(&BtVolumeControl::WorkerThread, this, deviceName, btAddr);
}

void BtVolumeControl::SetTargetRenderDevice(const std::wstring& targetRenderId) {
    {
        std::lock_guard<std::mutex> lk(targetMtx_);
        if (targetRenderId_ == targetRenderId) return;
        targetRenderId_ = targetRenderId;
    }
    renderDirty_.store(true);
    if (wakeEvent_) SetEvent(wakeEvent_);
}

void BtVolumeControl::Stop() {
    running_.store(false);
    if (wakeEvent_) SetEvent(wakeEvent_);
    if (workerTh_.joinable()) {
        workerTh_.join();
    }
    sessionBound_.store(false);
}

void BtVolumeControl::SetVolume(float v) {
    targetVolume_.store((std::max)(0.0f, (std::min)(1.0f, v)));
    dirty_.store(true);
    if (wakeEvent_) SetEvent(wakeEvent_);
}

void BtVolumeControl::SetMuted(bool muted) {
    targetMuted_.store(muted);
    dirty_.store(true);
    if (wakeEvent_) SetEvent(wakeEvent_);
}

void BtVolumeControl::WorkerThread(std::wstring deviceName, std::wstring btAddr) {
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool shouldUninit = SUCCEEDED(hrCom);

    // 启用 MMCSS Pro Audio 线程优先级，防止游戏高负载时音频断续
    using FnAvSet = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
    using FnAvRev = BOOL(WINAPI*)(HANDLE);
    HMODULE hAvrt = LoadLibraryW(L"avrt.dll");
    HANDLE hMmcss = nullptr;
    FnAvRev fnAvRevert = nullptr;
    if (hAvrt) {
        auto fnAvSet = reinterpret_cast<FnAvSet>(
            reinterpret_cast<void*>(GetProcAddress(hAvrt, "AvSetMmThreadCharacteristicsW")));
        fnAvRevert = reinterpret_cast<FnAvRev>(
            reinterpret_cast<void*>(GetProcAddress(hAvrt, "AvRevertMmThreadCharacteristics")));
        if (fnAvSet) {
            DWORD taskIdx = 0;
            hMmcss = fnAvSet(L"Pro Audio", &taskIdx);
        }
    }

    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&en))) || !en) {
        NotifyStatus(app::AudioState::Error, false, 0.0f);
        if (hMmcss && fnAvRevert) fnAvRevert(hMmcss);
        if (hAvrt) FreeLibrary(hAvrt);
        if (shouldUninit) CoUninitialize();
        return;
    }

    EndpointNotifier* notifier = new EndpointNotifier(wakeEvent_);
    bool notifierRegistered = SUCCEEDED(en->RegisterEndpointNotificationCallback(notifier));

    // WASAPI Capture 状态
    IAudioClient* pCapAC = nullptr;
    IAudioCaptureClient* pCapClient = nullptr;
    SampleFormatInfo capFmt;
    std::wstring openCapId;

    // WASAPI Render 状态
    IAudioClient* pRenAC = nullptr;
    IAudioRenderClient* pRenClient = nullptr;
    ISimpleAudioVolume* pRenVol = nullptr;
    UINT32 renBufFrames = 0;
    uint32_t renSampleRate = 0;
    std::wstring openRenderId;
    bool openRenderIsFallback = false;

    StereoRingBuffer ring;
    std::vector<float> tmpStereo;
    std::vector<float> popBuf;
    bool primed = false;
    int emptyRingStreak = 0;

    std::vector<MutedBridge> mutedBridges;

    auto closeCapture = [&]() {
        if (pCapAC) pCapAC->Stop();
        if (pCapClient) { pCapClient->Release(); pCapClient = nullptr; }
        if (pCapAC) { pCapAC->Release(); pCapAC = nullptr; }
        openCapId.clear();
        ring.Clear();
        primed = false;
        emptyRingStreak = 0;
    };

    auto closeRender = [&]() {
        if (pRenAC) pRenAC->Stop();
        if (pRenVol) { pRenVol->Release(); pRenVol = nullptr; }
        if (pRenClient) { pRenClient->Release(); pRenClient = nullptr; }
        if (pRenAC) { pRenAC->Release(); pRenAC = nullptr; }
        renBufFrames = 0;
        renSampleRate = 0;
        openRenderId.clear();
        openRenderIsFallback = false;
        sessionBound_.store(false);
    };

    auto openCapture = [&]() -> bool {
        closeCapture();
        std::wstring capId = FindA2dpCaptureEndpointId(en, deviceName, btAddr);
        if (capId.empty()) return false;

        IMMDevice* dev = nullptr;
        if (FAILED(en->GetDevice(capId.c_str(), &dev)) || !dev) return false;

        IAudioClient* ac = nullptr;
        HRESULT hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                   reinterpret_cast<void**>(&ac));
        dev->Release();
        if (FAILED(hr) || !ac) return false;

        WAVEFORMATEX* wfx = nullptr;
        hr = ac->GetMixFormat(&wfx);
        if (FAILED(hr) || !wfx) {
            ac->Release();
            return false;
        }
        SampleFormatInfo info = InspectFormat(wfx);
        if (!info.supported) {
            CoTaskMemFree(wfx);
            ac->Release();
            return false;
        }

        hr = ac->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000 /* 100ms */, 0, wfx, nullptr);
        CoTaskMemFree(wfx);
        if (FAILED(hr)) {
            ac->Release();
            return false;
        }

        IAudioCaptureClient* cap = nullptr;
        hr = ac->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&cap));
        if (FAILED(hr) || !cap) {
            ac->Release();
            return false;
        }

        hr = ac->Start();
        if (FAILED(hr)) {
            cap->Release();
            ac->Release();
            return false;
        }

        pCapAC = ac;
        pCapClient = cap;
        capFmt = info;
        openCapId = capId;
        ring.Reset(capFmt.sampleRate / 2); // 500ms 环形缓冲
        return true;
    };

    auto openRender = [&](uint32_t sampleRate) -> bool {
        closeRender();
        if (sampleRate == 0) sampleRate = 44100;

        std::wstring desiredId;
        {
            std::lock_guard<std::mutex> lk(targetMtx_);
            desiredId = targetRenderId_;
        }

        IMMDevice* dev = nullptr;
        bool usedFallback = false;
        if (!desiredId.empty()) {
            if (SUCCEEDED(en->GetDevice(desiredId.c_str(), &dev)) && dev) {
                DWORD st = 0;
                if (FAILED(dev->GetState(&st)) || st != DEVICE_STATE_ACTIVE) {
                    dev->Release();
                    dev = nullptr;
                }
            }
            if (!dev) usedFallback = true;
        }
        if (!dev) {
            if (FAILED(en->GetDefaultAudioEndpoint(eRender, eMultimedia, &dev)) || !dev) {
                return false;
            }
        }

        LPWSTR actualId = nullptr;
        if (SUCCEEDED(dev->GetId(&actualId)) && actualId) {
            openRenderId = actualId;
            CoTaskMemFree(actualId);
        }

        IAudioClient* ac = nullptr;
        HRESULT hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                   reinterpret_cast<void**>(&ac));
        dev->Release();
        if (FAILED(hr) || !ac) {
            openRenderId.clear();
            return false;
        }

        WAVEFORMATEXTENSIBLE wfx{};
        wfx.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        wfx.Format.nChannels = 2;
        wfx.Format.nSamplesPerSec = sampleRate;
        wfx.Format.wBitsPerSample = 32;
        wfx.Format.nBlockAlign = 8;
        wfx.Format.nAvgBytesPerSec = sampleRate * 8;
        wfx.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
        wfx.Samples.wValidBitsPerSample = 32;
        wfx.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        wfx.SubFormat = kSubTypeIeeeFloat;

        DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = ac->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 600000 /* 60ms */, 0,
                            &wfx.Format, nullptr);
        if (FAILED(hr)) {
            openRenderId.clear();
            ac->Release();
            return false;
        }

        IAudioRenderClient* rc = nullptr;
        hr = ac->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&rc));
        if (FAILED(hr) || !rc) {
            openRenderId.clear();
            ac->Release();
            return false;
        }

        // 先清 dirty_ 再读取目标音量与静音，避免与 UI 线程 SetVolume/SetMuted 竞态丢更新
        dirty_.store(false);
        ISimpleAudioVolume* sv = nullptr;
        if (SUCCEEDED(ac->GetService(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&sv))) && sv) {
            sv->SetMasterVolume(targetVolume_.load(), nullptr);
            sv->SetMute(targetMuted_.load() ? TRUE : FALSE, nullptr);
        }

        IAudioSessionControl* sc = nullptr;
        if (SUCCEEDED(ac->GetService(__uuidof(IAudioSessionControl), reinterpret_cast<void**>(&sc))) && sc) {
            std::wstring label = L"不吵队友";
            if (!deviceName.empty()) label += L" (" + deviceName + L")";
            sc->SetDisplayName(label.c_str(), nullptr);
            sc->Release();
        }

        UINT32 bufFrames = 0;
        ac->GetBufferSize(&bufFrames);
        hr = ac->Start();
        if (FAILED(hr)) {
            openRenderId.clear();
            if (sv) sv->Release();
            rc->Release();
            ac->Release();
            return false;
        }

        pRenAC = ac;
        pRenClient = rc;
        pRenVol = sv;
        renBufFrames = bufFrames;
        renSampleRate = sampleRate;
        openRenderIsFallback = usedFallback;
        sessionBound_.store(true);
        return true;
    };

    DWORD lastCapRetryTick = 0;
    DWORD lastRenRetryTick = 0;
    DWORD lastUiTick = 0;
    DWORD lastSvchostTick = 0;
    bool renOpenFailed = false;
    float smoothedPeak = 0.0f;
    app::AudioState lastUiState = app::AudioState::Idle;
    bool lastUiBound = false;

    while (running_.load()) {
        DWORD now = GetTickCount();
        bool capNotified = notifier->ConsumeCapReset();
        bool renNotified = notifier->ConsumeRenReset();
        bool targetChanged = renderDirty_.exchange(false);

        // 检查当前采集端点是否因设备切换/停用而失效或出现了更高优先级的活动端点
        if (pCapClient && capNotified) {
            std::wstring latestCap = FindA2dpCaptureEndpointId(en, deviceName, btAddr);
            if (latestCap.empty() || ToLower(latestCap) != ToLower(openCapId)) {
                closeCapture();
                closeRender();
                renOpenFailed = false;
            }
        }

        // 若没有捕获端，每 200ms 尝试打开 A2DP SNK 采集端点（收到设备新增通知时立即尝试）
        if (!pCapClient && (capNotified || (now - lastCapRetryTick >= 200))) {
            lastCapRetryTick = now;
            if (openCapture()) {
                lastRenRetryTick = now;
                renOpenFailed = !openRender(capFmt.sampleRate);
            }
        }

        // 若采集端已就绪但尚未建立输出，或目标输出设备/默认设备发生变化，则按节流策略建立/切换渲染流
        if (pCapClient && (!pRenClient || targetChanged || renNotified)) {
            std::wstring desiredId;
            {
                std::lock_guard<std::mutex> lk(targetMtx_);
                desiredId = targetRenderId_;
            }

            bool needOpen = !pRenClient;
            if (!needOpen) {
                if (targetChanged) {
                    needOpen = true;
                } else if (renNotified) {
                    if (desiredId.empty()) {
                        // 跟随系统默认：仅当默认设备 ID 真发生变化，或当前设备已停用时重建
                        IMMDevice* defDev = nullptr;
                        std::wstring defId;
                        if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eMultimedia, &defDev)) && defDev) {
                            LPWSTR id = nullptr;
                            if (SUCCEEDED(defDev->GetId(&id)) && id) {
                                defId = id;
                                CoTaskMemFree(id);
                            }
                            defDev->Release();
                        }
                        if (defId.empty() || ToLower(defId) != ToLower(openRenderId)) {
                            needOpen = true;
                        }
                    } else {
                        // 指定特定设备：若回退中且目标恢复活动，则切回目标；否则保持现状除非失效
                        IMMDevice* prefDev = nullptr;
                        bool prefActive = false;
                        if (SUCCEEDED(en->GetDevice(desiredId.c_str(), &prefDev)) && prefDev) {
                            DWORD st = 0;
                            if (SUCCEEDED(prefDev->GetState(&st)) && st == DEVICE_STATE_ACTIVE) {
                                prefActive = true;
                            }
                            prefDev->Release();
                        }
                        if (openRenderIsFallback && prefActive) {
                            needOpen = true;
                        }
                    }
                }
            }

            if (needOpen) {
                bool rateAllow = pRenClient || targetChanged || renNotified || (now - lastRenRetryTick >= 300);
                if (rateAllow) {
                    lastRenRetryTick = now;
                    renOpenFailed = !openRender(capFmt.sampleRate);
                }
            }
        }

        // 应用音量或静音更改（直接作用在独立播放会话上，绝对不动系统主音量）
        if (pRenVol && dirty_.exchange(false)) {
            pRenVol->SetMasterVolume(targetVolume_.load(), nullptr);
            pRenVol->SetMute(targetMuted_.load() ? TRUE : FALSE, nullptr);
        }

        // 定期检查是否还有残留的系统自带 svchost 桥接会话，如有则临时静音避免双倍声
        if (pCapClient && pRenClient && (now - lastSvchostTick >= 600)) {
            lastSvchostTick = now;
            MuteAnyActiveSvchostBridge(en, mutedBridges);
        }

        // 采集端拉取所有可用数据包
        float packetPeak = 0.0f;
        if (pCapClient) {
            UINT32 pkt = 0;
            HRESULT hrCap = S_OK;
            while (running_.load() && SUCCEEDED(hrCap = pCapClient->GetNextPacketSize(&pkt)) && pkt > 0) {
                BYTE* pData = nullptr;
                UINT32 numFrames = 0;
                DWORD flags = 0;
                hrCap = pCapClient->GetBuffer(&pData, &numFrames, &flags, nullptr, nullptr);
                if (FAILED(hrCap)) break;
                if (hrCap == AUDCLNT_S_BUFFER_EMPTY || numFrames == 0) {
                    pCapClient->ReleaseBuffer(0);
                    break;
                }

                if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) || !pData) {
                    tmpStereo.assign(static_cast<size_t>(numFrames) * 2, 0.0f);
                } else {
                    float pk = ConvertToStereoFloat(pData, numFrames, capFmt, tmpStereo);
                    if (pk > packetPeak) packetPeak = pk;
                }
                pCapClient->ReleaseBuffer(numFrames);
                ring.Push(tmpStereo.data(), numFrames);
            }
            if (FAILED(hrCap)) {
                closeCapture();
                closeRender();
                renOpenFailed = false;
            } else {
                // 延迟控制：如果堆积超过 125ms，丢弃旧帧回到 ~45ms 目标水位
                uint32_t maxWater = capFmt.sampleRate / 8;
                uint32_t targetWater = capFmt.sampleRate / 22;
                if (ring.Count() > maxWater) {
                    ring.DropOldest(ring.Count() - targetWater);
                }
            }
        }

        // 播放端写入渲染缓冲区
        if (pCapClient && pRenClient && renBufFrames > 0) {
            UINT32 padding = 0;
            HRESULT hrRen = pRenAC->GetCurrentPadding(&padding);
            if (SUCCEEDED(hrRen)) {
                const uint32_t prebufferFrames = capFmt.sampleRate / 50; // 20ms 起播预缓冲
                if (!primed && ring.Count() >= prebufferFrames) {
                    primed = true;
                    emptyRingStreak = 0;
                }
                UINT32 avail = (renBufFrames > padding) ? (renBufFrames - padding) : 0;
                if (primed && avail > 0 && ring.Count() > 0) {
                    emptyRingStreak = 0;
                    uint32_t toWrite = (std::min)(avail, ring.Count());
                    BYTE* pOut = nullptr;
                    hrRen = pRenClient->GetBuffer(toWrite, &pOut);
                    if (SUCCEEDED(hrRen) && pOut) {
                        popBuf.resize(static_cast<size_t>(toWrite) * 2);
                        ring.Pop(popBuf.data(), toWrite);
                        std::memcpy(pOut, popBuf.data(), static_cast<size_t>(toWrite) * 2 * sizeof(float));
                        pRenClient->ReleaseBuffer(toWrite, 0);
                    }
                } else if (avail > 0 && padding < (capFmt.sampleRate / 100)) {
                    // 手机暂停或断流保护：连续欠载达 ~20ms 后再进入静音保活，避免轻微抖动触发反复停顿
                    ++emptyRingStreak;
                    if (!primed || emptyRingStreak >= 4) {
                        primed = false;
                        uint32_t silFrames = (std::min)(avail, capFmt.sampleRate / 100);
                        BYTE* pOut = nullptr;
                        hrRen = pRenClient->GetBuffer(silFrames, &pOut);
                        if (SUCCEEDED(hrRen) && pOut) {
                            pRenClient->ReleaseBuffer(silFrames, AUDCLNT_BUFFERFLAGS_SILENT);
                        }
                    }
                }
            }
            if (FAILED(hrRen)) {
                closeRender();
            }
        }

        // 峰值平滑与状态上报（约 30Hz）
        float effectivePeak = targetMuted_.load() ? 0.0f : packetPeak * targetVolume_.load();
        if (effectivePeak > smoothedPeak) {
            smoothedPeak = effectivePeak;
        } else {
            smoothedPeak *= 0.82f;
            if (smoothedPeak < 0.002f) smoothedPeak = 0.0f;
        }

        bool boundNow = (pCapClient != nullptr && pRenClient != nullptr);
        sessionBound_.store(boundNow);
        app::AudioState uiState = boundNow
            ? app::AudioState::Streaming
            : ((pCapClient != nullptr && renOpenFailed)
                ? app::AudioState::Error
                : app::AudioState::WaitingSession);

        if (uiState != lastUiState || boundNow != lastUiBound || (now - lastUiTick >= 33)) {
            lastUiState = uiState;
            lastUiBound = boundNow;
            lastUiTick = now;
            NotifyStatus(uiState, boundNow, smoothedPeak);
        }

        WaitForSingleObject(wakeEvent_, pCapClient ? 5 : 50);
    }

    closeCapture();
    closeRender();
    RestoreMutedSvchostBridges(mutedBridges);
    NotifyStatus(app::AudioState::Idle, false, 0.0f);

    if (notifierRegistered) {
        en->UnregisterEndpointNotificationCallback(notifier);
    }
    notifier->Release();
    en->Release();

    if (hMmcss && fnAvRevert) fnAvRevert(hMmcss);
    if (hAvrt) FreeLibrary(hAvrt);
    if (shouldUninit) CoUninitialize();
}

} // namespace audio

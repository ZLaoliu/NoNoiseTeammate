// audio.cpp - 蓝牙音频 WASAPI 独立会话音量控制实现
#include "audio.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <cwctype>
#include <vector>
#include <algorithm>

namespace audio {

namespace {

const IID kIID_IAudioMeterInformation =
    { 0xC02216F6, 0x8C67, 0x4B5B, { 0x9D, 0x00, 0xD0, 0x08, 0xE7, 0x3E, 0x00, 0x64 } };

struct IAudioMeterInfoVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG   (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG   (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetPeakValue)(void* This, float* pfPeak);
    HRESULT (STDMETHODCALLTYPE* GetMeteringChannelCount)(void* This, UINT* pnChannelCount);
    HRESULT (STDMETHODCALLTYPE* GetChannelsPeakValues)(void* This, UINT32 u32ChannelCount, float* afPeakValues);
    HRESULT (STDMETHODCALLTYPE* QueryHardwareSupport)(void* This, DWORD* pdwHardwareSupportMask);
};
struct IAudioMeterInfo { IAudioMeterInfoVtbl* lpVtbl; };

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

bool IsIgnoredProcess(const std::wstring& procLower) {
    if (procLower.empty()) return false;
    static const wchar_t* kBlocklist[] = {
        L"steam.exe", L"steamwebhelper.exe", L"wallpaper64.exe", L"wallpaper32.exe",
        L"steelseriessonar.exe", L"steelseriesgg.exe", L"steelseriesengine.exe",
        L"chrome.exe", L"msedge.exe", L"firefox.exe", L"qq.exe", L"wechat.exe",
        L"cloudmusic.exe", L"qqmusic.exe", L"potplayermini64.exe", L"explorer.exe",
        L"discord.exe", L"vlc.exe", L"spotify.exe", L"obs64.exe"
    };
    for (const wchar_t* p : kBlocklist) {
        if (procLower == p) return true;
    }
    return false;
}

struct MatchedSession {
    ISimpleAudioVolume* vol = nullptr;
    IAudioMeterInfo* meter = nullptr;
    std::wstring instId;
    int score = 0;
    AudioSessionState state = AudioSessionStateInactive;
};

void ReleaseMatched(std::vector<MatchedSession>& list) {
    for (auto& m : list) {
        if (m.vol) { m.vol->Release(); m.vol = nullptr; }
        if (m.meter) { m.meter->lpVtbl->Release(m.meter); m.meter = nullptr; }
    }
    list.clear();
}

std::wstring GetDefaultMultimediaRenderIdLower(IMMDeviceEnumerator* en) {
    IMMDevice* defDev = nullptr;
    std::wstring out;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eMultimedia, &defDev)) && defDev) {
        LPWSTR id = nullptr;
        if (SUCCEEDED(defDev->GetId(&id)) && id) {
            out = ToLower(id);
            CoTaskMemFree(id);
        }
        defDev->Release();
    }
    return out;
}

// 在所有活动播放端点上检索最匹配的唯一蓝牙 A2DP 音频会话
std::vector<MatchedSession> FindBluetoothSessions(IMMDeviceEnumerator* en,
                                                  const std::wstring& deviceName,
                                                  const std::wstring& btAddr) {
    std::vector<MatchedSession> out;
    if (!en) return out;

    const std::wstring defaultEndIdLow = GetDefaultMultimediaRenderIdLower(en);
    const std::wstring nameLow = ToLower(deviceName);
    const std::wstring macHex = StripMacColonsLower(btAddr);

    std::vector<std::wstring> keywords;
    {
        std::wstring tok;
        for (wchar_t c : nameLow) {
            if (iswalnum(c) || c >= 0x4E00) {
                tok.push_back(c);
            } else if (!tok.empty()) {
                if (tok.size() >= 3 && tok != L"pro" && tok != L"max" && tok != L"audio")
                    keywords.push_back(tok);
                tok.clear();
            }
        }
        if (tok.size() >= 3 && tok != L"pro" && tok != L"max" && tok != L"audio")
            keywords.push_back(tok);
    }

    IMMDeviceCollection* col = nullptr;
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) || !col) return out;

    UINT devCount = 0;
    col->GetCount(&devCount);
    for (UINT d = 0; d < devCount; ++d) {
        IMMDevice* dev = nullptr;
        if (FAILED(col->Item(d, &dev)) || !dev) continue;

        LPWSTR devIdW = nullptr;
        std::wstring devIdLow;
        if (SUCCEEDED(dev->GetId(&devIdW)) && devIdW) {
            devIdLow = ToLower(devIdW);
            CoTaskMemFree(devIdW);
        }
        const bool isDefaultEndpoint = !defaultEndIdLow.empty() && (devIdLow == defaultEndIdLow);

        IAudioSessionManager2* mgr = nullptr;
        if (SUCCEEDED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(&mgr))) && mgr) {
            IAudioSessionEnumerator* se = nullptr;
            if (SUCCEEDED(mgr->GetSessionEnumerator(&se)) && se) {
                int sCount = 0;
                se->GetCount(&sCount);
                for (int i = 0; i < sCount; ++i) {
                    IAudioSessionControl* c1 = nullptr;
                    if (FAILED(se->GetSession(i, &c1)) || !c1) continue;

                    IAudioSessionControl2* c2 = nullptr;
                    if (SUCCEEDED(c1->QueryInterface(__uuidof(IAudioSessionControl2),
                                                     reinterpret_cast<void**>(&c2))) && c2) {
                        if (c2->IsSystemSoundsSession() != S_OK) {
                            AudioSessionState st = AudioSessionStateInactive;
                            c2->GetState(&st);
                            DWORD pid = 0;
                            c2->GetProcessId(&pid);

                            LPWSTR pDn = nullptr, pSid = nullptr, pSiid = nullptr, pIcon = nullptr;
                            c2->GetDisplayName(&pDn);
                            c2->GetSessionIdentifier(&pSid);
                            c2->GetSessionInstanceIdentifier(&pSiid);
                            c2->GetIconPath(&pIcon);

                            std::wstring dnLow = pDn ? ToLower(pDn) : L"";
                            std::wstring idLow;
                            if (pSid)  { idLow += ToLower(pSid);  idLow += L"|"; }
                            if (pSiid) { idLow += ToLower(pSiid); idLow += L"|"; }
                            if (pIcon) { idLow += ToLower(pIcon); }

                            std::wstring instId = pSiid ? pSiid : (pSid ? pSid : L"");

                            if (pDn) CoTaskMemFree(pDn);
                            if (pSid) CoTaskMemFree(pSid);
                            if (pSiid) CoTaskMemFree(pSiid);
                            if (pIcon) CoTaskMemFree(pIcon);

                            std::wstring proc = GetProcessBaseNameLower(pid);
                            if (!IsIgnoredProcess(proc) && st != AudioSessionStateExpired) {
                                int score = 0;
                                // 仅对会话标识符/图标路径/显示名中的明确蓝牙与设备特征打分；
                                // 不将设备型号关键字直接匹配到任意第三方播放器显示名，防止误绑普通播放器。
                                if (!macHex.empty() &&
                                    (idLow.find(macHex) != std::wstring::npos ||
                                     dnLow.find(macHex) != std::wstring::npos)) {
                                    score += 100;
                                }
                                if (idLow.find(L"bthenum") != std::wstring::npos) score += 90;
                                if (idLow.find(L"a2dp") != std::wstring::npos ||
                                    dnLow.find(L"a2dp") != std::wstring::npos ||
                                    idLow.find(L"snk") != std::wstring::npos ||
                                    dnLow.find(L"snk") != std::wstring::npos) {
                                    score += 80;
                                }
                                if (idLow.find(L"bluetooth") != std::wstring::npos ||
                                    dnLow.find(L"bluetooth") != std::wstring::npos ||
                                    dnLow.find(L"蓝牙") != std::wstring::npos) {
                                    score += 60;
                                }
                                // 仅当已是系统服务/零进程或标识符自身含设备关键字时才附加关键词分
                                if (proc == L"svchost.exe" || pid == 0 || score > 0) {
                                    for (const auto& kw : keywords) {
                                        if (idLow.find(kw) != std::wstring::npos ||
                                            dnLow.find(kw) != std::wstring::npos) {
                                            score += 50;
                                            break;
                                        }
                                    }
                                }

                                // 仅限默认输出端点的活跃 svchost.exe 非系统提示音会话，作为兜底候选
                                if (score == 0 && isDefaultEndpoint && proc == L"svchost.exe" &&
                                    st == AudioSessionStateActive &&
                                    dnLow.find(L"audiosrv.dll,-202") == std::wstring::npos &&
                                    idLow.find(L"audiosrv.dll,-202") == std::wstring::npos) {
                                    score = 30;
                                }

                                if (score > 0) {
                                    if (st == AudioSessionStateActive) score += 20;
                                    if (isDefaultEndpoint) score += 5;
                                    ISimpleAudioVolume* sav = nullptr;
                                    if (SUCCEEDED(c2->QueryInterface(__uuidof(ISimpleAudioVolume),
                                                                     reinterpret_cast<void**>(&sav))) && sav) {
                                        IAudioMeterInfo* meter = nullptr;
                                        c2->QueryInterface(kIID_IAudioMeterInformation,
                                                           reinterpret_cast<void**>(&meter));
                                        out.push_back({ sav, meter, std::move(instId), score, st });
                                    }
                                }
                            }
                        }
                        c2->Release();
                    }
                    c1->Release();
                }
                se->Release();
            }
            mgr->Release();
        }
        dev->Release();
    }
    col->Release();

    std::sort(out.begin(), out.end(), [](const MatchedSession& a, const MatchedSession& b) {
        return a.score > b.score;
    });
    return out;
}

} // namespace

BtVolumeControl::BtVolumeControl() {
    wakeEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

BtVolumeControl::~BtVolumeControl() {
    SetStatusCallback(nullptr);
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
    StatusCallback cbCopy;
    {
        std::lock_guard<std::mutex> lk(cbMtx_);
        cbCopy = statusCb_;
    }
    if (cbCopy) cbCopy(st, bound, peak);
}

void BtVolumeControl::Start(const std::wstring& deviceName, const std::wstring& btAddr,
                            float initialVolume, bool initialMuted) {
    Stop();
    if (initialVolume < 0.0f) initialVolume = 0.0f;
    if (initialVolume > 1.0f) initialVolume = 1.0f;
    targetVolume_.store(initialVolume);
    targetMuted_.store(initialMuted);
    dirty_.store(true);
    sessionBound_.store(false);
    running_.store(true);
    if (wakeEvent_) ResetEvent(wakeEvent_);
    workerTh_ = std::thread([this, deviceName, btAddr]() {
        WorkerThread(deviceName, btAddr);
    });
}

void BtVolumeControl::Stop() {
    running_.store(false);
    if (wakeEvent_) SetEvent(wakeEvent_);
    if (workerTh_.joinable()) workerTh_.join();
    sessionBound_.store(false);
}

void BtVolumeControl::SetVolume(float v) {
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    targetVolume_.store(v);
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
    const bool needUninit = SUCCEEDED(hrCom);
    if (FAILED(hrCom) && hrCom != RPC_E_CHANGED_MODE) {
        NotifyStatus(app::AudioState::Error, false, 0.0f);
        return;
    }

    IMMDeviceEnumerator* en = nullptr;
    HRESULT hrEn = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&en));
    if (FAILED(hrEn) || !en) {
        NotifyStatus(app::AudioState::Error, false, 0.0f);
        if (needUninit) CoUninitialize();
        return;
    }

    std::wstring lastBoundInstId;

    while (running_.load()) {
        std::vector<MatchedSession> sessions = FindBluetoothSessions(en, deviceName, btAddr);
        const bool bound = !sessions.empty();
        sessionBound_.store(bound);

        // 先消费 dirty_ 再读取目标音量与静音状态，避免丢更新窗口
        bool needApply = dirty_.exchange(false);
        float curVol = targetVolume_.load();
        bool curMute = targetMuted_.load();

        bool isActive = false;
        float maxPeak = 0.0f;

        if (bound) {
            // 仅作用于得分最高的最优匹配会话，防止误操作其他无关会话
            MatchedSession& best = sessions[0];
            isActive = (best.state == AudioSessionStateActive);
            const bool newSession = (best.instId != lastBoundInstId);

            if (needApply || newSession) {
                HRESULT hrV = best.vol->SetMasterVolume(curVol, nullptr);
                HRESULT hrM = best.vol->SetMute(curMute ? TRUE : FALSE, nullptr);
                if (SUCCEEDED(hrV) && SUCCEEDED(hrM)) {
                    lastBoundInstId = best.instId;
                } else {
                    dirty_.store(true); // 应用失败则下次循环重试
                }
            }

            if (best.meter) {
                float p = 0.0f;
                if (SUCCEEDED(best.meter->lpVtbl->GetPeakValue(best.meter, &p))) maxPeak = p;
            }
        } else {
            lastBoundInstId.clear();
        }

        if (running_.load()) {
            app::AudioState st = bound
                ? ((isActive || maxPeak > 0.001f) ? app::AudioState::Streaming : app::AudioState::WaitingSession)
                : app::AudioState::WaitingSession;
            NotifyStatus(st, bound, maxPeak);
        }

        ReleaseMatched(sessions);

        if (!running_.load()) break;
        if (wakeEvent_) {
            WaitForSingleObject(wakeEvent_, bound ? 350 : 500);
        } else {
            Sleep(350);
        }
    }

    en->Release();
    if (needUninit) CoUninitialize();
}

} // namespace audio

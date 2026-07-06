// audio.cpp - WASAPI 音频播放器
// 功能：接收 PCM 数据，用 WASAPI 渲染到默认音频端点
#include "audio.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <propvarutil.h>
#include <functiondiscoverykeys_devpkey.h>
#include <chrono>
#include <thread>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "winmm.lib")

namespace audio {

AudioPlayer::AudioPlayer() {}

AudioPlayer::~AudioPlayer() {
    Stop();
}

bool AudioPlayer::Init() {
    return true;
}

void AudioPlayer::Start() {
    if (running_) return;
    running_ = true;
    renderTh_ = std::thread([this]() { RenderThread(); });
}

void AudioPlayer::Stop() {
    if (!running_) return;
    running_ = false;
    playing_ = false;
    if (renderTh_.joinable()) renderTh_.join();
    CloseDevice();
}

bool AudioPlayer::SetVolume(float v) {
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    volume_ = v;
    return true;
}

void AudioPlayer::FeedPcm(const short* pcm, int frames, int sampleRate, int channels) {
    if (!running_ || !pcm || frames <= 0) return;

    // 如果格式变了，重新打开设备
    if (sampleRate != sampleRate_ || channels != channels_) {
        sampleRate_ = sampleRate;
        channels_ = channels;
        CloseDevice();
    }

    int totalSamples = frames * channels;

    std::lock_guard<std::mutex> lk(mtx_);

    // 确保缓冲足够大
    size_t minSize = (size_t)totalSamples * 4; // 4 倍余量
    if (buffer_.size() < minSize) {
        buffer_.resize(minSize, 0);
        bufWritePos_ = 0;
        bufReadPos_ = 0;
    }

    // 写入环形缓冲
    for (int i = 0; i < totalSamples; i++) {
        buffer_[bufWritePos_] = pcm[i];
        bufWritePos_ = (bufWritePos_ + 1) % buffer_.size();
        if (bufWritePos_ == bufReadPos_) {
            // 满了，覆盖最旧的
            bufReadPos_ = (bufReadPos_ + 1) % buffer_.size();
        }
    }
}

bool AudioPlayer::OpenDevice(int sampleRate, int channels) {
    HRESULT hr;
    IMMDeviceEnumerator* devEnum = nullptr;
    IMMDevice* dev = nullptr;

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, IID_PPV_ARGS(&devEnum));
    if (FAILED(hr)) return false;

    hr = devEnum->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    if (FAILED(hr) || !dev) {
        devEnum->Release();
        return false;
    }

    hr = dev->Activate(__uuidof(IAudioClient),
        CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&audioClient_));
    if (FAILED(hr) || !audioClient_) {
        dev->Release();
        devEnum->Release();
        return false;
    }

    // 构造 PCM 格式
    WAVEFORMATEXTENSIBLE wfx{};
    wfx.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    wfx.Format.nChannels = (WORD)channels;
    wfx.Format.nSamplesPerSec = (DWORD)sampleRate;
    wfx.Format.wBitsPerSample = 16;
    wfx.Format.nBlockAlign = (WORD)(channels * 2);
    wfx.Format.nAvgBytesPerSec = (DWORD)(sampleRate * channels * 2);
    wfx.Format.cbSize = 22;
    wfx.Samples.wValidBitsPerSample = 16;
    wfx.dwChannelMask = (channels == 1) ? SPEAKER_FRONT_CENTER :
        SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    wfx.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;

    // 尝试初始化
    REFERENCE_TIME hnsBuf = 200 * 10000; // 200ms 缓冲
    hr = audioClient_->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
        hnsBuf, 0, &wfx.Format, nullptr);
    if (FAILED(hr)) {
        // 如果失败，尝试获取混合格式
        WAVEFORMATEX* mixFmt = nullptr;
        if (SUCCEEDED(audioClient_->GetMixFormat(&mixFmt)) && mixFmt) {
            // 用混合格式重新初始化
            hr = audioClient_->Initialize(AUDCLNT_SHAREMODE_SHARED,
                AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                hnsBuf, 0, mixFmt, nullptr);
            CoTaskMemFree(mixFmt);
        }
    }

    if (FAILED(hr)) {
        audioClient_->Release();
        audioClient_ = nullptr;
        dev->Release();
        devEnum->Release();
        return false;
    }

    // 设置事件
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    audioClient_->SetEventHandle(event_);

    // 获取 buffer 大小
    audioClient_->GetBufferSize(&bufferFrames_);

    // 获取渲染客户端
    hr = audioClient_->GetService(IID_PPV_ARGS(&renderClient_));
    if (FAILED(hr) || !renderClient_) {
        CloseHandle(event_);
        event_ = nullptr;
        audioClient_->Release();
        audioClient_ = nullptr;
        dev->Release();
        devEnum->Release();
        return false;
    }

    // 启动
    audioClient_->Start();

    dev->Release();
    devEnum->Release();

    playing_ = true;
    return true;
}

void AudioPlayer::CloseDevice() {
    if (audioClient_) {
        audioClient_->Stop();
        if (renderClient_) {
            renderClient_->Release();
            renderClient_ = nullptr;
        }
        audioClient_->Release();
        audioClient_ = nullptr;
    }
    if (event_) {
        CloseHandle(event_);
        event_ = nullptr;
    }
    playing_ = false;
}

void AudioPlayer::RenderThread() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    // 等待数据到来后再打开设备
    while (running_) {
        bool hasData = false;
        {
            std::lock_guard<std::mutex> lk(mtx_);
            hasData = bufWritePos_ != bufReadPos_;
        }

        if (!hasData) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            continue;
        }

        // 打开设备
        if (!audioClient_) {
            if (!OpenDevice(sampleRate_, channels_)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                continue;
            }
        }

        // 渲染循环
        while (running_ && audioClient_) {
            // 等待缓冲可用
            UINT32 padding = 0;
            audioClient_->GetCurrentPadding(&padding);
            UINT32 available = bufferFrames_ - padding;

            if (available < 16) {
                // 等待事件或短延迟
                if (event_) WaitForSingleObject(event_, 10);
                else std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }

            // 从环形缓冲读取数据
            std::lock_guard<std::mutex> lk(mtx_);
            int framesToWrite = (int)available;
            int samplesAvail = 0;
            if (bufWritePos_ >= bufReadPos_) {
                samplesAvail = (int)(bufWritePos_ - bufReadPos_);
            } else {
                samplesAvail = (int)(buffer_.size() - bufReadPos_ + bufWritePos_);
            }

            int framesAvail = samplesAvail / channels_;
            if (framesToWrite > framesAvail) framesToWrite = framesAvail;

            if (framesToWrite <= 0) {
                // 没有数据，填充静音
                BYTE* buf = nullptr;
                if (SUCCEEDED(renderClient_->GetBuffer(available, &buf))) {
                    memset(buf, 0, (size_t)available * channels_ * 2);
                    renderClient_->ReleaseBuffer(available, 0);
                }
                continue;
            }

            // 写入播放缓冲
            BYTE* pBuf = nullptr;
            if (FAILED(renderClient_->GetBuffer(framesToWrite, &pBuf))) {
                break;
            }

            short* dst = (short*)pBuf;
            float vol = volume_;
            int samples = framesToWrite * channels_;

            for (int i = 0; i < samples; i++) {
                int val = (int)(buffer_[bufReadPos_] * vol);
                if (val > 32767) val = 32767;
                if (val < -32768) val = -32768;
                dst[i] = (short)val;
                bufReadPos_ = (bufReadPos_ + 1) % buffer_.size();
            }

            renderClient_->ReleaseBuffer(framesToWrite, 0);
        }
    }

    CloseDevice();
    CoUninitialize();
}

// ========== BtVolumeControl 实现 ==========

BtVolumeControl::BtVolumeControl() {}

BtVolumeControl::~BtVolumeControl() {
    Release();
}

void BtVolumeControl::Release() {
    if (sessionVolume_) {
        sessionVolume_->Release();
        sessionVolume_ = nullptr;
    }
    if (endpointVolume_) {
        endpointVolume_->Release();
        endpointVolume_ = nullptr;
    }
    if (enumerator_) {
        enumerator_->Release();
        enumerator_ = nullptr;
    }
}

bool BtVolumeControl::BindToDevice(const std::wstring& deviceName, const std::wstring& btAddr) {
    lastDeviceName_ = deviceName;
    lastBtAddr_ = btAddr;
    Release();
    // 先尝试会话音量，失败再找端点音量
    if (FindSession()) return true;
    return FindEndpoint(deviceName, btAddr);
}

void BtVolumeControl::Rebind() {
    Release();
    if (!lastDeviceName_.empty() || !lastBtAddr_.empty()) {
        FindEndpoint(lastDeviceName_, lastBtAddr_);
    }
}

bool BtVolumeControl::FindSession() {
    app::Log(L"[Audio] 尝试查找音频会话...");

    IMMDeviceEnumerator* en = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en);
    if (FAILED(hr) || !en) {
        app::Log(L"[Audio] 创建枚举器失败: 0x%08X", (unsigned)hr);
        return false;
    }

    IMMDevice* dev = nullptr;
    hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    if (FAILED(hr) || !dev) {
        app::Log(L"[Audio] 获取默认设备失败: 0x%08X", (unsigned)hr);
        en->Release();
        return false;
    }

    // 尝试 IAudioSessionManager2
    IAudioSessionManager2* mgr2 = nullptr;
    hr = dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr2);
    app::Log(L"[Audio] Activate IAudioSessionManager2: 0x%08X", (unsigned)hr);

    if (SUCCEEDED(hr) && mgr2) {
        IAudioSessionEnumerator* enumSessions = nullptr;
        hr = mgr2->GetSessionEnumerator(&enumSessions);
        app::Log(L"[Audio] GetSessionEnumerator: 0x%08X", (unsigned)hr);

        if (SUCCEEDED(hr) && enumSessions) {
            int count = 0;
            enumSessions->GetCount(&count);
            app::Log(L"[Audio] 发现 %d 个会话", count);

            for (int i = 0; i < count; i++) {
                IAudioSessionControl* ctrl = nullptr;
                if (FAILED(enumSessions->GetSession(i, &ctrl)) || !ctrl) continue;

                IAudioSessionControl2* ctrl2 = nullptr;
                hr = ctrl->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&ctrl2);
                if (SUCCEEDED(hr) && ctrl2) {
                    DWORD pid = 0;
                    ctrl2->GetProcessId(&pid);

                    LPWSTR displayName = nullptr;
                    ctrl2->GetDisplayName(&displayName);

                    AudioSessionState state = AudioSessionStateInactive;
                    ctrl2->GetState(&state);

                    app::Log(L"[Audio] 会话[%d]: pid=%d state=%d name=%ls",
                        i, pid, state, displayName ? displayName : L"(null)");

                    if (displayName) CoTaskMemFree(displayName);

                    // 获取 ISimpleAudioVolume
                    ISimpleAudioVolume* sav = nullptr;
                    hr = ctrl2->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&sav);
                    if (SUCCEEDED(hr) && sav) {
                        // 如果是活动会话，绑定它
                        if (state == AudioSessionStateActive) {
                            sessionVolume_ = sav;
                            app::Log(L"[Audio] 已绑定活动会话[%d]", i);
                            ctrl2->Release();
                            ctrl->Release();
                            enumSessions->Release();
                            mgr2->Release();
                            dev->Release();
                            en->Release();
                            return true;
                        }
                        sav->Release();
                    }
                    ctrl2->Release();
                }
                ctrl->Release();
            }
            enumSessions->Release();
        }
        mgr2->Release();
    }

    // 尝试 IAudioSessionManager (旧接口)
    IAudioSessionManager* mgr = nullptr;
    hr = dev->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr, (void**)&mgr);
    app::Log(L"[Audio] Activate IAudioSessionManager: 0x%08X", (unsigned)hr);

    if (SUCCEEDED(hr) && mgr) {
        ISimpleAudioVolume* sav = nullptr;
        hr = mgr->GetSimpleAudioVolume(nullptr, 0, &sav);
        app::Log(L"[Audio] GetSimpleAudioVolume: 0x%08X", (unsigned)hr);

        if (SUCCEEDED(hr) && sav) {
            sessionVolume_ = sav;
            app::Log(L"[Audio] 已绑定默认会话");
            mgr->Release();
            dev->Release();
            en->Release();
            return true;
        }
        mgr->Release();
    }

    dev->Release();
    en->Release();
    app::Log(L"[Audio] 会话音量绑定失败");
    return false;
}

void BtVolumeControl::ListAllSessions() {
    IMMDeviceEnumerator* en = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en);
    if (FAILED(hr) || !en) {
        app::Log(L"[Audio] 创建枚举器失败: 0x%08X", (unsigned)hr);
        return;
    }

    IMMDevice* dev = nullptr;
    hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    if (FAILED(hr) || !dev) {
        app::Log(L"[Audio] 获取默认设备失败: 0x%08X", (unsigned)hr);
        en->Release();
        return;
    }

    IAudioSessionManager2* mgr2 = nullptr;
    hr = dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr2);
    app::Log(L"[Audio] Activate IAudioSessionManager2: 0x%08X", (unsigned)hr);

    if (SUCCEEDED(hr) && mgr2) {
        IAudioSessionEnumerator* enumSessions = nullptr;
        hr = mgr2->GetSessionEnumerator(&enumSessions);
        app::Log(L"[Audio] GetSessionEnumerator: 0x%08X", (unsigned)hr);

        if (SUCCEEDED(hr) && enumSessions) {
            int count = 0;
            enumSessions->GetCount(&count);
            app::Log(L"[Audio] 发现 %d 个会话", count);

            for (int i = 0; i < count; i++) {
                IAudioSessionControl* ctrl = nullptr;
                if (FAILED(enumSessions->GetSession(i, &ctrl)) || !ctrl) continue;

                IAudioSessionControl2* ctrl2 = nullptr;
                hr = ctrl->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&ctrl2);
                if (SUCCEEDED(hr) && ctrl2) {
                    DWORD pid = 0;
                    ctrl2->GetProcessId(&pid);

                    LPWSTR displayName = nullptr;
                    ctrl2->GetDisplayName(&displayName);

                    AudioSessionState state = AudioSessionStateInactive;
                    ctrl2->GetState(&state);

                    float vol = 0;
                    ISimpleAudioVolume* sav = nullptr;
                    hr = ctrl2->QueryInterface(__uuidof(ISimpleAudioVolume), (void**)&sav);
                    if (SUCCEEDED(hr) && sav) {
                        sav->GetMasterVolume(&vol);
                        sav->Release();
                    }

                    app::Log(L"[Audio] 会话[%d]: pid=%d state=%d vol=%.2f name=%ls",
                        i, pid, state, vol, displayName ? displayName : L"(null)");

                    if (displayName) CoTaskMemFree(displayName);
                    ctrl2->Release();
                }
                ctrl->Release();
            }
            enumSessions->Release();
        }
        mgr2->Release();
    } else {
        IAudioSessionManager* mgr = nullptr;
        hr = dev->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr, (void**)&mgr);
        app::Log(L"[Audio] Activate IAudioSessionManager: 0x%08X", (unsigned)hr);
        if (SUCCEEDED(hr) && mgr) {
            ISimpleAudioVolume* sav = nullptr;
            hr = mgr->GetSimpleAudioVolume(nullptr, 0, &sav);
            app::Log(L"[Audio] GetSimpleAudioVolume: 0x%08X", (unsigned)hr);
            if (sav) sav->Release();
            mgr->Release();
        }
    }

    dev->Release();
    en->Release();
}

bool BtVolumeControl::FindEndpoint(const std::wstring& deviceName, const std::wstring& btAddr) {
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

    // 提取设备名中的关键词（如 "iqoo"）
    std::wstring keyword;
    size_t spacePos = devNameLower.find(L' ');
    if (spacePos != std::wstring::npos) {
        keyword = devNameLower.substr(0, spacePos);
    } else {
        keyword = devNameLower;
    }

    bool found = false;
    for (UINT i = 0; i < count; i++) {
        IMMDevice* dev = nullptr;
        if (FAILED(collection->Item(i, &dev))) continue;

        // 获取设备ID
        LPWSTR devIdStr = nullptr;
        hr = dev->GetId(&devIdStr);
        std::wstring deviceId;
        if (SUCCEEDED(hr) && devIdStr) {
            deviceId = devIdStr;
            CoTaskMemFree(devIdStr);
        }

        IPropertyStore* props = nullptr;
        if (FAILED(dev->OpenPropertyStore(STGM_READ, &props))) {
            dev->Release();
            continue;
        }

        PROPVARIANT pv;
        PropVariantInit(&pv);

        std::wstring friendlyName;
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR) {
            friendlyName = pv.pwszVal;
        }
        PropVariantClear(&pv);

        props->Release();

        // 检查名称是否匹配
        std::wstring nameLower = friendlyName;
        for (auto& c : nameLower) c = towlower(c);
        std::wstring idLower = deviceId;
        for (auto& c : idLower) c = towlower(c);

        bool match = false;

        // 匹配1：设备ID包含bthenum（蓝牙枚举）
        if (idLower.find(L"bthenum") != std::wstring::npos) {
            match = true;
        }

        // 匹配2：名称包含关键词
        if (!match && !keyword.empty() && nameLower.find(keyword) != std::wstring::npos) {
            match = true;
        }

        // 匹配3：名称包含蓝牙/A2DP等关键词 + 设备关键词
        if (!match) {
            if (nameLower.find(L"蓝牙") != std::wstring::npos ||
                nameLower.find(L"bluetooth") != std::wstring::npos ||
                nameLower.find(L"a2dp") != std::wstring::npos ||
                nameLower.find(L"sink") != std::wstring::npos) {
                if (!keyword.empty() && nameLower.find(keyword) != std::wstring::npos) {
                    match = true;
                }
            }
        }

        // 匹配4：设备ID包含蓝牙地址
        if (!match && !addrNoColon.empty()) {
            if (idLower.find(addrNoColon) != std::wstring::npos) {
                match = true;
            }
        }

        if (match) {
            // 找到设备，获取音量接口
            hr = dev->Activate(__uuidof(IAudioEndpointVolume),
                CLSCTX_ALL, nullptr, (void**)&endpointVolume_);
            if (SUCCEEDED(hr) && endpointVolume_) {
                app::Log(L"[Audio] 绑定到音频设备: %ls", friendlyName.c_str());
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
    if (v < 0) v = 0;
    if (v > 1) v = 1;
    if (sessionVolume_) {
        HRESULT hr = sessionVolume_->SetMasterVolume(v, nullptr);
        app::Log(L"[Audio] 会话音量设置: %.2f hr=0x%08X", v, (unsigned)hr);
        return SUCCEEDED(hr);
    }
    if (endpointVolume_) {
        HRESULT hr = endpointVolume_->SetMasterVolumeLevelScalar(v, nullptr);
        return SUCCEEDED(hr);
    }
    return false;
}

float BtVolumeControl::GetVolume() {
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

void BtVolumeControl::ListAllRenderDevices() {
    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&enumerator);
    if (FAILED(hr) || !enumerator) {
        app::Log(L"[Audio] 创建设备枚举器失败: 0x%08X", hr);
        return;
    }

    IMMDeviceCollection* collection = nullptr;
    hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr) || !collection) {
        enumerator->Release();
        return;
    }

    UINT count = 0;
    collection->GetCount(&count);
    app::Log(L"[Audio] 音频渲染设备列表 (共 %d 个):", count);

    for (UINT i = 0; i < count; i++) {
        IMMDevice* dev = nullptr;
        if (FAILED(collection->Item(i, &dev))) continue;

        // 获取设备ID
        LPWSTR devId = nullptr;
        hr = dev->GetId(&devId);
        std::wstring deviceId;
        if (SUCCEEDED(hr) && devId) {
            deviceId = devId;
            CoTaskMemFree(devId);
        }

        IPropertyStore* props = nullptr;
        if (FAILED(dev->OpenPropertyStore(STGM_READ, &props))) {
            dev->Release();
            continue;
        }

        PROPVARIANT pv;
        PropVariantInit(&pv);

        std::wstring friendlyName;
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR) {
            friendlyName = pv.pwszVal;
        }
        PropVariantClear(&pv);

        app::Log(L"[Audio]   [%d] %ls", i, friendlyName.c_str());
        app::Log(L"[Audio]       ID: %ls", deviceId.c_str());

        props->Release();
        dev->Release();
    }

    collection->Release();
    enumerator->Release();
}

// ===== 音频设备枚举与切换 =====

static std::wstring GetDeviceId(IMMDevice* dev) {
    if (!dev) return L"";
    LPWSTR id = nullptr;
    std::wstring result;
    if (SUCCEEDED(dev->GetId(&id)) && id) {
        result = id;
        CoTaskMemFree(id);
    }
    return result;
}

static std::wstring GetDefaultRenderDeviceId() {
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)) || !en)
        return L"";
    IMMDevice* dev = nullptr;
    std::wstring id;
    if (SUCCEEDED(en->GetDefaultAudioEndpoint(eRender, eConsole, &dev)) && dev) {
        id = GetDeviceId(dev);
        dev->Release();
    }
    en->Release();
    return id;
}

std::vector<AudioDeviceInfo> EnumRenderDevices() {
    std::vector<AudioDeviceInfo> result;
    IMMDeviceEnumerator* en = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)) || !en)
        return result;

    std::wstring defaultId = GetDefaultRenderDeviceId();

    IMMDeviceCollection* col = nullptr;
    if (FAILED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) || !col) {
        en->Release();
        return result;
    }

    UINT count = 0;
    col->GetCount(&count);
    for (UINT i = 0; i < count; i++) {
        IMMDevice* dev = nullptr;
        if (FAILED(col->Item(i, &dev))) continue;

        AudioDeviceInfo info;
        info.id = GetDeviceId(dev);
        info.isDefault = (info.id == defaultId);

        IPropertyStore* props = nullptr;
        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR)
                info.name = pv.pwszVal;
            PropVariantClear(&pv);
            props->Release();
        }
        if (info.name.empty()) info.name = L"(未知设备)";
        result.push_back(info);
        dev->Release();
    }
    col->Release();
    en->Release();
    return result;
}

// IPolicyConfig - 切换默认音频设备
typedef struct IPolicyConfigVistaVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG (STDMETHODCALLTYPE *Release)(void* This);
    void* GetMixFormat;
    void* GetDeviceFormat;
    void* SetDeviceFormat;
    void* GetProcessingPeriod;
    void* SetProcessingPeriod;
    void* GetShareMode;
    void* SetShareMode;
    void* GetPropertyValue;
    void* SetPropertyValue;
    HRESULT (STDMETHODCALLTYPE *SetDefaultEndpoint)(void* This, LPCWSTR pwstrDeviceId, ERole erole);
    void* SetEndpointVisibility;
} IPolicyConfigVistaVtbl;
typedef struct { IPolicyConfigVistaVtbl* lpVtbl; } IPolicyConfigVista;

static const IID CLSID_PolicyConfigVistaClient =
    { 0x294935ce, 0xf637, 0x4e7c, { 0xa4, 0x1b, 0xab, 0x25, 0x54, 0x60, 0xb8, 0x62 } };
static const IID IID_IPolicyConfigVista =
    { 0x568b9108, 0x44bf, 0x40b4, { 0x90, 0x06, 0x86, 0xaf, 0xe5, 0xb5, 0xa6, 0x20 } };

bool SetDefaultRenderDevice(const std::wstring& deviceId) {
    if (deviceId.empty()) return false;

    IPolicyConfigVista* pConfig = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_PolicyConfigVistaClient, nullptr,
        CLSCTX_ALL, IID_IPolicyConfigVista, (void**)&pConfig);
    if (FAILED(hr) || !pConfig) {
        app::Log(L"[Audio] 切换输出设备失败");
        return false;
    }

    ERole roles[] = { eConsole, eMultimedia, eCommunications };
    bool ok = true;
    for (ERole role : roles) {
        if (FAILED(pConfig->lpVtbl->SetDefaultEndpoint(pConfig, deviceId.c_str(), role)))
            ok = false;
    }
    pConfig->lpVtbl->Release(pConfig);

    if (ok) app::Log(L"[Audio] 已切换输出设备");
    else app::Log(L"[Audio] 切换输出设备失败");
    return ok;
}

} // namespace audio

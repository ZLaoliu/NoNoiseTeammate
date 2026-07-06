// audio_capture.cpp - WASAPI 音频捕获
#include "audio_capture.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <propvarutil.h>
#include <functiondiscoverykeys_devpkey.h>
#include <setupapi.h>
#include <initguid.h>
#include <chrono>
#include <thread>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "setupapi.lib")

namespace audio {

DEFINE_GUID(KSCATEGORY_AUDIO_GUID,
    0x6994AD04, 0x93EF, 0x11D0, 0xA3, 0xCC, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96);

AudioCapture::AudioCapture() {}

AudioCapture::~AudioCapture() {
    Stop();
}

std::vector<AudioCaptureDevice> AudioCapture::EnumerateDevices() {
    std::vector<AudioCaptureDevice> result;

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    IMMDeviceEnumerator* devEnum = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, IID_PPV_ARGS(&devEnum));
    if (FAILED(hr)) return result;

    IMMDeviceCollection* collection = nullptr;
    hr = devEnum->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr) || !collection) {
        devEnum->Release();
        return result;
    }

    UINT count = 0;
    collection->GetCount(&count);

    for (UINT i = 0; i < count; i++) {
        IMMDevice* dev = nullptr;
        if (FAILED(collection->Item(i, &dev)) || !dev) continue;

        AudioCaptureDevice info;

        // 获取设备 ID
        LPWSTR id = nullptr;
        if (SUCCEEDED(dev->GetId(&id)) && id) {
            info.id = id;
            CoTaskMemFree(id);
        }

        // 获取设备名称
        IPropertyStore* props = nullptr;
        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
            PROPVARIANT pv;
            PropVariantInit(&pv);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &pv)) && pv.vt == VT_LPWSTR) {
                info.name = pv.pwszVal;
            }
            PropVariantClear(&pv);
            props->Release();
        }

        result.push_back(info);
        app::Log(L"[Capture] 发现设备: %ls", info.name.c_str());

        dev->Release();
    }

    collection->Release();
    devEnum->Release();
    return result;
}

std::vector<AudioCaptureDevice> AudioCapture::EnumerateBtDevices() {
    std::vector<AudioCaptureDevice> result;

    // 先枚举所有 KSCATEGORY_AUDIO 设备接口，找到 A2DP SNK 设备 (路径以 \snk 结尾)
    HDEVINFO hDevInfo = SetupDiGetClassDevsW(&KSCATEGORY_AUDIO_GUID, nullptr, nullptr,
        DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (hDevInfo == INVALID_HANDLE_VALUE) return result;

    SP_DEVICE_INTERFACE_DATA ifData{};
    ifData.cbSize = sizeof(ifData);

    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(hDevInfo, nullptr, &KSCATEGORY_AUDIO_GUID, i, &ifData); i++) {
        DWORD requiredSize = 0;
        SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, nullptr, 0, &requiredSize, nullptr);
        if (requiredSize == 0) continue;

        std::vector<BYTE> detailBuf(requiredSize);
        SP_DEVICE_INTERFACE_DETAIL_DATA_W* pDetail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W*)detailBuf.data();
        pDetail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

        SP_DEVINFO_DATA devInfo{};
        devInfo.cbSize = sizeof(devInfo);

        if (!SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, pDetail, requiredSize, &requiredSize, &devInfo))
            continue;

        std::wstring devicePath = pDetail->DevicePath;

        // 过滤 A2DP SNK 设备：路径以 \snk 结尾
        size_t len = devicePath.size();
        if (len < 4 || devicePath.substr(len - 4) != L"\\snk")
            continue;

        // 获取友好名称
        WCHAR friendlyName[256] = { 0 };
        DWORD regType = 0, bytes = 0;
        if (!SetupDiGetDeviceRegistryPropertyW(hDevInfo, &devInfo, SPDRP_FRIENDLYNAME,
            &regType, (PBYTE)friendlyName, sizeof(friendlyName), &bytes))
            continue;

        AudioCaptureDevice dev;
        dev.name = friendlyName;
        dev.interfacePath = devicePath;

        // 从路径中提取蓝牙地址
        std::wstring pathLower = devicePath;
        for (auto& c : pathLower) c = towlower(c);

        size_t bthPos = pathLower.find(L"bthenum");
        if (bthPos != std::wstring::npos) {
            for (size_t p = bthPos; p + 12 <= pathLower.size(); p++) {
                bool isAddr = true;
                for (int j = 0; j < 12; j++) {
                    wchar_t c = pathLower[p + j];
                    if (!iswdigit(c) && !(c >= L'a' && c <= L'f')) {
                        isAddr = false;
                        break;
                    }
                }
                if (isAddr) {
                    std::wstring addr = pathLower.substr(p, 12);
                    std::wstring formatted;
                    for (int j = 0; j < 6; j++) {
                        if (j > 0) formatted += L':';
                        formatted += std::wstring(1, towupper(addr[j * 2]));
                        formatted += std::wstring(1, towupper(addr[j * 2 + 1]));
                    }
                    dev.btAddr = formatted;
                    break;
                }
            }
        }

        // 获取 WASAPI 端点 ID (设备接口路径 + \snk 就是 WASAPI 的端点 ID 吗？不对)
        // WASAPI 端点 ID 是不同的格式。我们需要用 IMMDeviceEnumerator 来映射。
        // 简化方案：用设备名称匹配来找到对应的 WASAPI 捕获设备

        result.push_back(dev);
        app::Log(L"[Capture] 发现蓝牙设备: %ls [%ls]", friendlyName, dev.btAddr.c_str());
    }

    SetupDiDestroyDeviceInfoList(hDevInfo);
    return result;
}

bool AudioCapture::Start(const std::wstring& deviceId, CaptureCallback callback) {
    if (running_) return false;
    if (!callback) return false;

    callback_ = std::move(callback);
    deviceId_ = deviceId;
    running_ = true;
    captureTh_ = std::thread([this]() { CaptureThread(); });
    return true;
}

void AudioCapture::Stop() {
    if (!running_) return;
    running_ = false;
    if (captureTh_.joinable()) captureTh_.join();
    CloseDevice();
    callback_ = nullptr;
}

bool AudioCapture::OpenDevice(const std::wstring& deviceId) {
    HRESULT hr;
    IMMDeviceEnumerator* devEnum = nullptr;
    IMMDevice* dev = nullptr;

    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
        CLSCTX_ALL, IID_PPV_ARGS(&devEnum));
    if (FAILED(hr)) return false;

    // 如果 deviceId 是空的，用默认捕获设备
    if (deviceId.empty()) {
        hr = devEnum->GetDefaultAudioEndpoint(eCapture, eConsole, &dev);
    } else {
        hr = devEnum->GetDevice(deviceId.c_str(), &dev);
    }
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

    // 获取设备混合格式
    hr = audioClient_->GetMixFormat(&mixFormat_);
    if (FAILED(hr) || !mixFormat_) {
        audioClient_->Release();
        audioClient_ = nullptr;
        dev->Release();
        devEnum->Release();
        return false;
    }

    app::Log(L"[Capture] 设备格式: %d Hz, %d 通道, %d bit",
        mixFormat_->nSamplesPerSec, mixFormat_->nChannels, mixFormat_->wBitsPerSample);

    // 初始化音频客户端 (捕获模式)
    REFERENCE_TIME hnsBuf = 200 * 10000; // 200ms 缓冲
    hr = audioClient_->Initialize(AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
        hnsBuf, 0, mixFormat_, nullptr);
    if (FAILED(hr)) {
        CoTaskMemFree(mixFormat_);
        mixFormat_ = nullptr;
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

    // 获取捕获客户端
    hr = audioClient_->GetService(IID_PPV_ARGS(&captureClient_));
    if (FAILED(hr) || !captureClient_) {
        CloseHandle(event_);
        event_ = nullptr;
        CoTaskMemFree(mixFormat_);
        mixFormat_ = nullptr;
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

    capturing_ = true;
    app::Log(L"[Capture] 音频捕获已启动");
    return true;
}

void AudioCapture::CloseDevice() {
    capturing_ = false;
    if (audioClient_) {
        audioClient_->Stop();
        if (captureClient_) {
            captureClient_->Release();
            captureClient_ = nullptr;
        }
        audioClient_->Release();
        audioClient_ = nullptr;
    }
    if (mixFormat_) {
        CoTaskMemFree(mixFormat_);
        mixFormat_ = nullptr;
    }
    if (event_) {
        CloseHandle(event_);
        event_ = nullptr;
    }
    app::Log(L"[Capture] 音频捕获已停止");
}

void AudioCapture::CaptureThread() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    // 先尝试打开设备
    if (!OpenDevice(deviceId_)) {
        app::Log(L"[Capture] 打开捕获设备失败");
        running_ = false;
        return;
    }

    // 捕获循环
    while (running_ && audioClient_) {
        // 等待数据
        DWORD waitResult = WaitForSingleObject(event_, 100);
        if (waitResult == WAIT_TIMEOUT) continue;

        // 获取捕获数据
        UINT32 packetSize = 0;
        HRESULT hr = captureClient_->GetNextPacketSize(&packetSize);
        if (FAILED(hr)) {
            app::Log(L"[Capture] GetNextPacketSize 失败: 0x%08X", hr);
            break;
        }

        while (packetSize > 0) {
            BYTE* pData = nullptr;
            UINT32 numFrames = 0;
            DWORD flags = 0;
            UINT64 devicePos = 0, qpcPos = 0;

            hr = captureClient_->GetBuffer(&pData, &numFrames, &flags, &devicePos, &qpcPos);
            if (FAILED(hr)) break;

            // 只处理 PCM 16-bit 数据
            if (mixFormat_ && mixFormat_->wBitsPerSample == 16 &&
                (mixFormat_->wFormatTag == WAVE_FORMAT_PCM ||
                 mixFormat_->wFormatTag == WAVE_FORMAT_EXTENSIBLE)) {

                const short* pcm = (const short*)pData;
                if (callback_) {
                    callback_(pcm, (int)numFrames,
                        (int)mixFormat_->nSamplesPerSec,
                        (int)mixFormat_->nChannels);
                }
            }

            captureClient_->ReleaseBuffer(numFrames);
            captureClient_->GetNextPacketSize(&packetSize);
        }
    }

    CloseDevice();
    CoUninitialize();
}

} // namespace audio

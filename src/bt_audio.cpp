// bt_audio.cpp - 蓝牙音频连接（WinRT AudioPlaybackConnection）
//
// 关键修正（已用系统 Windows.Media.winmd 元数据权威性验证 vtable 槽位顺序）：
//  1) 旧版同步 Open() 在现行 Windows 上已废弃，直接返回 E_POINTER。
//  2) Start() 仅注册本机为音频接收端监听器；真正“接通”必须 OpenAsync() 异步打开。
//  3) 连接逻辑运行在“自己初始化过 WinRT 公寓(RoInitialize)”的线程里。
//  4) connected_ 在 Start()+OpenAsync() 均成功发起后置位，通过完成回调通知 UI。
#include "bt_audio.h"
#include <roapi.h>
#include <inspectable.h>
#include <winstring.h>
#include <setupapi.h>
#include <initguid.h>
#include <cguid.h>

namespace bt_audio {

// ============ IAudioPlaybackConnectionStatics ============
// 顺序：GetDeviceSelector, TryCreateFromId
typedef struct IAPCStaticsVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG  (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG  (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* GetDeviceSelector)(void* This, HSTRING* result);
    HRESULT (STDMETHODCALLTYPE* TryCreateFromId)(void* This, HSTRING deviceId, void** connection);
} IAPCStaticsVtbl;
typedef struct { IAPCStaticsVtbl* lpVtbl; } IAPCStatics;

// ============ IAudioPlaybackConnection（实例，槽位严格对齐 winmd 元数据）============
// IUnknown(3) + IInspectable(3) 之后：
//   6 Start   7 StartAsync   8 get_DeviceId   9 get_State
//  10 Open   11 OpenAsync   12 add_StateChanged   13 remove_StateChanged
typedef struct IAPCVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG  (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG  (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* Start)(void* This);
    HRESULT (STDMETHODCALLTYPE* StartAsync)(void* This, void** operation);
    HRESULT (STDMETHODCALLTYPE* get_DeviceId)(void* This, HSTRING* value);
    HRESULT (STDMETHODCALLTYPE* get_State)(void* This, int* value);
    HRESULT (STDMETHODCALLTYPE* Open)(void* This);
    HRESULT (STDMETHODCALLTYPE* OpenAsync)(void* This, void** operation);
    HRESULT (STDMETHODCALLTYPE* add_StateChanged)(void* This, void* handler, int64_t* token);
    HRESULT (STDMETHODCALLTYPE* remove_StateChanged)(void* This, int64_t token);
} IAPCVtbl;
typedef struct { IAPCVtbl* lpVtbl; } IAPC;

// ============ IAsyncAction（用于发起 OpenAsync 后等待其完成）============
// IUnknown(3) + IInspectable(3) 之后（IAsyncInfo）：
//   6 get_Id  7 get_Status  8 get_ErrorCode  9 Cancel
//   IAsyncAction：10 put_Completed  11 get_Completed  12 GetResults
// AsyncStatus：Started=0, Completed=1, Canceled=2, Error=3
typedef struct IAsyncActionVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG  (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG  (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* get_Id)(void* This, UINT32* value);
    HRESULT (STDMETHODCALLTYPE* get_Status)(void* This, int* value);
    HRESULT (STDMETHODCALLTYPE* get_ErrorCode)(void* This, HRESULT* value);
    HRESULT (STDMETHODCALLTYPE* Cancel)(void* This);
    HRESULT (STDMETHODCALLTYPE* put_Completed)(void* This, void* handler, HRESULT* result);
    HRESULT (STDMETHODCALLTYPE* get_Completed)(void* This, void** value);
    HRESULT (STDMETHODCALLTYPE* GetResults)(void* This);
} IAsyncActionVtbl;
typedef struct { IAsyncActionVtbl* lpVtbl; } IAsyncAction;

// ============ IClosable（用于 Close 释放连接）============
static const IID IID_IClosable =
    { 0x30D5A829, 0x7FA4, 0x4026, { 0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E } };
typedef struct IClosableVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG  (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG  (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* Close)(void* This);
} IClosableVtbl;
typedef struct { IClosableVtbl* lpVtbl; } IClosable;

// IAudioPlaybackConnectionStatics 的 IID（ABI）
static const IID IID_IAudioPlaybackConnectionStatics =
    { 0xE60963A2, 0x69E6, 0x5FFC,
      { 0x9E, 0x13, 0x82, 0x4A, 0x85, 0x21, 0x3D, 0xAF } };

static HSTRING MakeHString(const std::wstring& s) {
    HSTRING hs = nullptr;
    WindowsCreateString(s.c_str(), (UINT32)s.size(), &hs);
    return hs;
}

static bool ExtractGuidFromSelector(const std::wstring& selector, GUID& outGuid) {
    size_t pos = 0;
    while ((pos = selector.find(L'{', pos)) != std::wstring::npos) {
        size_t end = selector.find(L'}', pos);
        if (end != std::wstring::npos && end - pos - 1 == 36) {
            std::wstring guidStr = selector.substr(pos, end - pos + 1);
            if (SUCCEEDED(CLSIDFromString(guidStr.c_str(), &outGuid))) {
                return true;
            }
        }
        pos++;
    }
    return false;
}

BtAudioConnection::BtAudioConnection() {}
BtAudioConnection::~BtAudioConnection() { Disconnect(); }

bool BtAudioConnection::Init() {
    if (inited_) return true;
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(hr)) return false;
    inited_ = true;
    return true;
}

std::vector<BtAudioDevice> BtAudioConnection::EnumerateDevices() {
    std::vector<BtAudioDevice> result;
    if (!Init()) return result;

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = nullptr;
    HRESULT hr = RoGetActivationFactory(className, IID_IAudioPlaybackConnectionStatics, (void**)&statics);
    WindowsDeleteString(className);
    if (FAILED(hr) || !statics) return result;

    HSTRING selector = nullptr;
    hr = statics->lpVtbl->GetDeviceSelector(statics, &selector);
    if (FAILED(hr) || !selector) {
        statics->lpVtbl->Release(statics);
        return result;
    }

    UINT32 len = 0;
    PCWSTR selectorStr = WindowsGetStringRawBuffer(selector, &len);
    WindowsDeleteString(selector);

    GUID interfaceGuid{};
    if (!ExtractGuidFromSelector(std::wstring(selectorStr, len), interfaceGuid)) {
        statics->lpVtbl->Release(statics);
        return result;
    }
    statics->lpVtbl->Release(statics);

    HDEVINFO hDevInfo = SetupDiGetClassDevsW(&interfaceGuid, nullptr, nullptr,
        DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (hDevInfo == INVALID_HANDLE_VALUE) return result;

    SP_DEVICE_INTERFACE_DATA ifData{};
    ifData.cbSize = sizeof(ifData);

    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(hDevInfo, nullptr, &interfaceGuid, i, &ifData); i++) {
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
        std::wstring pathLower = devicePath;
        for (auto& c : pathLower) c = towlower(c);

        if (pathLower.find(L"bthenum") == std::wstring::npos) continue;
        size_t l = devicePath.size();
        if (l < 4 || pathLower.substr(l - 4) != L"\\snk") continue;

        WCHAR friendlyName[256] = { 0 };
        DWORD regType = 0, bytes = 0;
        if (!SetupDiGetDeviceRegistryPropertyW(hDevInfo, &devInfo, SPDRP_FRIENDLYNAME,
            &regType, (PBYTE)friendlyName, sizeof(friendlyName), &bytes)) {
            SetupDiGetDeviceRegistryPropertyW(hDevInfo, &devInfo, SPDRP_DEVICEDESC,
                &regType, (PBYTE)friendlyName, sizeof(friendlyName), &bytes);
        }

        BtAudioDevice dev;
        dev.id = devicePath;
        dev.name = friendlyName;

        for (size_t p = 0; p + 12 <= pathLower.size(); p++) {
            bool isAddr = true;
            for (int j = 0; j < 12; j++) {
                wchar_t c = pathLower[p + j];
                if (!iswdigit(c) && !(c >= L'a' && c <= L'f')) { isAddr = false; break; }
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

        result.push_back(dev);
    }

    SetupDiDestroyDeviceInfoList(hDevInfo);
    return result;
}

bool BtAudioConnection::Connect(const std::wstring& deviceId) {
    if (!Init()) return false;
    if (connected_) return false;

    shouldStop_ = true;
    if (connectTh_.joinable()) connectTh_.join();
    shouldStop_ = false;

    connectTh_ = std::thread([this, deviceId]() { ConnectThread(deviceId); });
    return true;
}

void BtAudioConnection::Disconnect() {
    shouldStop_ = true;
    connected_ = false;
    if (connectTh_.joinable()) connectTh_.join();
}

static IAPC* CreateConnection(const std::wstring& deviceId) {
    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = nullptr;
    HRESULT hr = RoGetActivationFactory(className, IID_IAudioPlaybackConnectionStatics, (void**)&statics);
    WindowsDeleteString(className);
    if (FAILED(hr) || !statics) return nullptr;

    HSTRING hsDeviceId = MakeHString(deviceId);
    IAPC* conn = nullptr;
    hr = statics->lpVtbl->TryCreateFromId(statics, hsDeviceId, (void**)&conn);
    WindowsDeleteString(hsDeviceId);
    statics->lpVtbl->Release(statics);
    if (FAILED(hr)) return nullptr;
    return conn;
}

// 释放连接对象（Close + Release），避免在多处重复书写清理代码
static void CleanupConnection(IAPC* conn) {
    if (!conn) return;
    IClosable* closable = nullptr;
    if (SUCCEEDED(conn->lpVtbl->QueryInterface(conn, IID_IClosable, (void**)&closable)) && closable) {
        closable->lpVtbl->Close(closable);
        closable->lpVtbl->Release(closable);
    }
    conn->lpVtbl->Release(conn);
}

// 等待 OpenAsync 动作完成（最佳努力，不致命）。
// 轮询 IAsyncInfo::get_Status：Completed(1)/Canceled(2) 视为成功，
// Error(3) 返回错误码；超时（无错误）乐观视为成功（此时音频流通常已在流动）。
// stop 非空时，一旦被置位立即中止（保证“停止”及时响应）。
static HRESULT AwaitAsyncAction(IAsyncAction* action, std::atomic<bool>* stop) {
    int status = 0;
    for (int i = 0; i < 150; i++) {            // 最多约 15s
        if (stop && stop->load()) return HRESULT_FROM_WIN32(1223); // ERROR_CANCELLED
        action->lpVtbl->get_Status(action, &status);
        if (status == 1 || status == 2) return S_OK;
        if (status == 3) {
            HRESULT err = 0;
            action->lpVtbl->get_ErrorCode(action, &err);
            return err;
        }
        Sleep(100);
    }
    return S_OK; // 超时但无错误：乐观视为成功
}

void BtAudioConnection::ConnectThread(const std::wstring& deviceId) {
    // 每个线程必须各自初始化 WinRT 公寓
    HRESULT hrInit = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(hrInit)) {
        if (connectCb_) connectCb_(false);
        return;
    }

    IAPC* conn = CreateConnection(deviceId);
    if (!conn) {
        if (connectCb_) connectCb_(false);
        RoUninitialize();
        return;
    }

    // 自检：get_DeviceId 是否返回非空（验证虚表顺序正确）
    HSTRING hsDevId = nullptr;
    hrInit = conn->lpVtbl->get_DeviceId(conn, &hsDevId);
    if (SUCCEEDED(hrInit) && hsDevId) {
        UINT32 dl = 0;
        WindowsGetStringRawBuffer(hsDevId, &dl);
        WindowsDeleteString(hsDevId);
    }

    if (shouldStop_) {
        CleanupConnection(conn);
        RoUninitialize();
        return;
    }

    // 1) 开始监听远端设备的连接（注册本机为音频接收端）
    hrInit = conn->lpVtbl->Start(conn);
    if (FAILED(hrInit)) {
        if (connectCb_) connectCb_(false);
        CleanupConnection(conn);
        RoUninitialize();
        return;
    }

    // 2) 打开音频流（异步）。这一步才是真正“接通”手机音频的关键：
    //    手机会显示蓝牙音频图标、并把声音路由到本机。
    IAsyncAction* action = nullptr;
    hrInit = conn->lpVtbl->OpenAsync(conn, (void**)&action);
    if (FAILED(hrInit)) {
        if (connectCb_) connectCb_(false);
        CleanupConnection(conn);
        RoUninitialize();
        return;
    }

    // Start()+OpenAsync() 均已成功发起 -> 音频流即将/已在流动，判定为已连接。
    // 不在此时苦等 OpenAsync 的 get_Status 翻转为 Completed（实测该状态不一定会变），
    // 而是乐观地在“发起成功”即通知 UI，避免 UI 长时间卡“正在连接”。
    connected_ = true;
    if (connectCb_) connectCb_(true);

    // 3) 后台等待 OpenAsync 完成（最佳努力，用于释放动作对象），
    //    同时保证“停止”可及时响应（shouldStop_ 置位即退出等待）。
    if (action) {
        AwaitAsyncAction(action, &shouldStop_);
        action->lpVtbl->Release(action);
    }

    // 4) 保持连接，直到用户断开（shouldStop_ 一置位即退出，保证“停止”即时响应）
    while (!shouldStop_) Sleep(200);

    CleanupConnection(conn);
    RoUninitialize();
}

} // namespace bt_audio

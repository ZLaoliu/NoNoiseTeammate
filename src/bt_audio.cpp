// bt_audio.cpp - 蓝牙音频连接（WinRT AudioPlaybackConnection）
#include "bt_audio.h"
#include <roapi.h>
#include <inspectable.h>
#include <winstring.h>
#include <setupapi.h>
#include <initguid.h>
#include <cguid.h>

namespace bt_audio {

typedef struct IAPCStaticsVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG (STDMETHODCALLTYPE *Release)(void* This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(void* This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void* This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void* This, TrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *GetDeviceSelector)(void* This, HSTRING* result);
    HRESULT (STDMETHODCALLTYPE *TryCreateFromId)(void* This, HSTRING deviceId, void** connection);
} IAPCStaticsVtbl;
typedef struct { IAPCStaticsVtbl* lpVtbl; } IAPCStatics;

typedef struct IAPCVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG (STDMETHODCALLTYPE *Release)(void* This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(void* This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void* This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void* This, TrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *Start)(void* This);
    HRESULT (STDMETHODCALLTYPE *StartAsync)(void* This, void** action);
    HRESULT (STDMETHODCALLTYPE *get_DeviceId)(void* This, HSTRING* value);
    HRESULT (STDMETHODCALLTYPE *get_State)(void* This, int* value);
    HRESULT (STDMETHODCALLTYPE *Open)(void* This);
    HRESULT (STDMETHODCALLTYPE *OpenAsync)(void* This, void** operation);
    HRESULT (STDMETHODCALLTYPE *add_StateChanged)(void* This, void* handler, int64_t* token);
    HRESULT (STDMETHODCALLTYPE *remove_StateChanged)(void* This, int64_t token);
} IAPCVtbl;
typedef struct { IAPCVtbl* lpVtbl; } IAPC;

static const IID IID_IClosable =
    { 0x30D5A829, 0x7FA4, 0x4026, { 0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E } };

typedef struct IClosableVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG (STDMETHODCALLTYPE *Release)(void* This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(void* This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void* This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void* This, TrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *Close)(void* This);
} IClosableVtbl;
typedef struct { IClosableVtbl* lpVtbl; } IClosable;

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
                app::Log(L"[BtAudio] 提取 GUID: %ls", guidStr.c_str());
                return true;
            }
        }
        pos++;
    }
    return false;
}

BtAudioConnection::BtAudioConnection() {}

BtAudioConnection::~BtAudioConnection() {
    Disconnect();
}

bool BtAudioConnection::Init() {
    if (inited_) return true;
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(hr)) {
        app::Log(L"[BtAudio] RoInitialize 失败: 0x%08X", hr);
        return false;
    }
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

    if (FAILED(hr) || !statics) {
        app::Log(L"[BtAudio] 获取激活工厂失败: 0x%08X", hr);
        return result;
    }

    HSTRING selector = nullptr;
    hr = statics->lpVtbl->GetDeviceSelector(statics, &selector);
    if (FAILED(hr) || !selector) {
        app::Log(L"[BtAudio] GetDeviceSelector 失败: 0x%08X", hr);
        statics->lpVtbl->Release(statics);
        return result;
    }

    UINT32 len = 0;
    PCWSTR selectorStr = WindowsGetStringRawBuffer(selector, &len);
    app::Log(L"[BtAudio] 设备选择器: %ls", selectorStr);
    WindowsDeleteString(selector);

    GUID interfaceGuid{};
    if (!ExtractGuidFromSelector(std::wstring(selectorStr, len), interfaceGuid)) {
        statics->lpVtbl->Release(statics);
        return result;
    }

    statics->lpVtbl->Release(statics);

    HDEVINFO hDevInfo = SetupDiGetClassDevsW(&interfaceGuid, nullptr, nullptr,
        DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (hDevInfo == INVALID_HANDLE_VALUE) {
        app::Log(L"[BtAudio] SetupDiGetClassDevs 失败: %lu", GetLastError());
        return result;
    }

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
        size_t len = devicePath.size();
        if (len < 4 || pathLower.substr(len - 4) != L"\\snk") continue;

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
        app::Log(L"[BtAudio] 发现设备[%d]: %ls [%ls]", (int)result.size() - 1, friendlyName, dev.btAddr.c_str());
    }

    SetupDiDestroyDeviceInfoList(hDevInfo);
    app::Log(L"[BtAudio] 共发现 %d 个设备", (int)result.size());
    return result;
}

bool BtAudioConnection::Connect(const std::wstring& deviceId) {
    if (!Init()) return false;
    if (connected_) return false;

    Disconnect();
    shouldStop_ = false;
    connectTh_ = std::thread([this, deviceId]() { ConnectThread(deviceId); });
    return true;
}

void BtAudioConnection::Disconnect() {
    shouldStop_ = true;
    connected_ = false;

    if (connectTh_.joinable()) {
        connectTh_.detach();
        app::Log(L"[BtAudio] 正在断开连接...");
    }

    if (connection_) {
        IAPC* conn = (IAPC*)connection_;
        connection_ = nullptr;
        IClosable* closable = nullptr;
        HRESULT hr = conn->lpVtbl->QueryInterface(conn, IID_IClosable, (void**)&closable);
        if (SUCCEEDED(hr) && closable) {
            app::Log(L"[BtAudio] 关闭连接...");
            hr = closable->lpVtbl->Close(closable);
            app::Log(L"[BtAudio] Close 结果: 0x%08X", hr);
            closable->lpVtbl->Release(closable);
        } else {
            app::Log(L"[BtAudio] QI IClosable 失败: 0x%08X", hr);
        }
        conn->lpVtbl->Release(conn);
    }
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
    return conn;
}

void BtAudioConnection::ConnectThread(const std::wstring& deviceId) {
    app::Log(L"[BtAudio] 正在建立音频连接...");

    // 第一次连接（预热）：只 Start，不 Open，激活系统 A2DP Sink 服务
    // 这样第二次真正连接时就能直接听到声音
    if (!preheated_) {
        app::Log(L"[BtAudio] 首次连接，正在预热系统服务...");
        IAPC* warmupConn = CreateConnection(deviceId);
        if (warmupConn) {
            HRESULT hr = warmupConn->lpVtbl->Start(warmupConn);
            if (SUCCEEDED(hr)) {
                Sleep(200);
                IClosable* closable = nullptr;
                hr = warmupConn->lpVtbl->QueryInterface(warmupConn, IID_IClosable, (void**)&closable);
                if (SUCCEEDED(hr) && closable) {
                    closable->lpVtbl->Close(closable);
                    closable->lpVtbl->Release(closable);
                }
                preheated_ = true;
                app::Log(L"[BtAudio] 预热完成");
            }
            warmupConn->lpVtbl->Release(warmupConn);
        }

        if (shouldStop_) {
            app::Log(L"[BtAudio] 用户已取消");
            return;
        }
    }

    // 真正的连接
    IAPC* conn = CreateConnection(deviceId);
    if (!conn) {
        app::Log(L"[BtAudio] 创建连接对象失败");
        return;
    }

    app::Log(L"[BtAudio] 连接对象创建成功");
    connection_ = conn;

    int state = -1;
    conn->lpVtbl->get_State(conn, &state);
    app::Log(L"[BtAudio] 初始状态: %d (0=Closed, 1=Opened)", state);

    app::Log(L"[BtAudio] 步骤1: 调用 Start...");
    HRESULT hr = conn->lpVtbl->Start(conn);
    app::Log(L"[BtAudio] Start 返回: 0x%08X", hr);

    if (SUCCEEDED(hr)) {
        conn->lpVtbl->get_State(conn, &state);
        app::Log(L"[BtAudio] Start 后状态: %d", state);
    }

    if (shouldStop_) {
        app::Log(L"[BtAudio] 用户已取消");
        return;
    }

    app::Log(L"[BtAudio] 步骤2: 调用 Open...");
    hr = conn->lpVtbl->Open(conn);
    app::Log(L"[BtAudio] Open 返回: 0x%08X", hr);

    conn->lpVtbl->get_State(conn, &state);
    app::Log(L"[BtAudio] Open 后状态: %d", state);

    int pollCount = 0;
    while (pollCount < 150 && !shouldStop_) {
        conn->lpVtbl->get_State(conn, &state);
        if (state == 1) {
            app::Log(L"[BtAudio] 状态变为 Opened (轮询 %d 次, 约 %dms)", pollCount, pollCount * 100);
            break;
        }
        if (pollCount % 10 == 0) {
            app::Log(L"[BtAudio] 等待 Opened... (%dms, state=%d)", pollCount * 100, state);
        }
        Sleep(100);
        pollCount++;
    }

    connected_ = true;
    if (state == 1) {
        app::Log(L"[BtAudio] 蓝牙音频连接成功！音频应已在系统中播放");
    } else {
        app::Log(L"[BtAudio] 状态=%d，音频可能仍会播放", state);
    }
    app::Log(L"[BtAudio] 提示：请确保手机已选择电脑作为音频输出设备");
}

} // namespace bt_audio

bool bt_audio::BtAudioConnection::preheated_ = false;

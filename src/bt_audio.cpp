// bt_audio.cpp - WinRT AudioPlaybackConnection A2DP Sink 连接实现
#include "bt_audio.h"
#include <windows.h>
#include <roapi.h>
#include <inspectable.h>
#include <winstring.h>
#include <asyncinfo.h>
#include <setupapi.h>
#include <bluetoothapis.h>
#include <initguid.h>
#include <cwctype>
#include <algorithm>
#include <cstdio>

namespace bt_audio {

namespace {

// ============ WinRT GUID 定义 ============
const IID kIID_IAudioPlaybackConnectionStatics =
    { 0xE60963A2, 0x69E6, 0x5FFC, { 0x9E, 0x13, 0x82, 0x4A, 0x85, 0x21, 0x3D, 0xAF } };
const IID kIID_IClosable =
    { 0x30D5A829, 0x7FA4, 0x4026, { 0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E } };

// ============ WinRT C ABI 虚表声明（避免 GCC -O2 对匿名命名空间纯虚类错误去虚化） ============
struct IAsyncActionWinRTVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG   (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG   (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* put_Completed)(void* This, void* handler);
    HRESULT (STDMETHODCALLTYPE* get_Completed)(void* This, void** handler);
    HRESULT (STDMETHODCALLTYPE* GetResults)(void* This);
};
struct IAsyncActionWinRT { IAsyncActionWinRTVtbl* lpVtbl; };

struct IAudioPlaybackConnectionOpenResultVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG   (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG   (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* get_Status)(void* This, int* value);
    HRESULT (STDMETHODCALLTYPE* get_ExtendedError)(void* This, HRESULT* value);
};
struct IAudioPlaybackConnectionOpenResult { IAudioPlaybackConnectionOpenResultVtbl* lpVtbl; };

struct IAsyncOperationOpenResultVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG   (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG   (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* put_Completed)(void* This, void* handler);
    HRESULT (STDMETHODCALLTYPE* get_Completed)(void* This, void** handler);
    HRESULT (STDMETHODCALLTYPE* GetResults)(void* This, IAudioPlaybackConnectionOpenResult** results);
};
struct IAsyncOperationOpenResult { IAsyncOperationOpenResultVtbl* lpVtbl; };

struct IAudioPlaybackConnectionStaticsVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG   (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG   (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* GetDeviceSelector)(void* This, HSTRING* result);
    HRESULT (STDMETHODCALLTYPE* TryCreateFromId)(void* This, HSTRING deviceId, void** connection);
};
struct IAudioPlaybackConnectionStatics { IAudioPlaybackConnectionStaticsVtbl* lpVtbl; };

struct IAudioPlaybackConnectionVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG   (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG   (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* Start)(void* This);
    HRESULT (STDMETHODCALLTYPE* StartAsync)(void* This, IAsyncActionWinRT** operation);
    HRESULT (STDMETHODCALLTYPE* get_DeviceId)(void* This, HSTRING* value);
    HRESULT (STDMETHODCALLTYPE* get_State)(void* This, int* value);
    HRESULT (STDMETHODCALLTYPE* Open)(void* This, IAudioPlaybackConnectionOpenResult** result);
    HRESULT (STDMETHODCALLTYPE* OpenAsync)(void* This, IAsyncOperationOpenResult** operation);
    HRESULT (STDMETHODCALLTYPE* add_StateChanged)(void* This, void* handler, INT64* token);
    HRESULT (STDMETHODCALLTYPE* remove_StateChanged)(void* This, INT64 token);
};
struct IAudioPlaybackConnection { IAudioPlaybackConnectionVtbl* lpVtbl; };

struct IClosableVtbl {
    HRESULT (STDMETHODCALLTYPE* QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG   (STDMETHODCALLTYPE* AddRef)(void* This);
    ULONG   (STDMETHODCALLTYPE* Release)(void* This);
    HRESULT (STDMETHODCALLTYPE* GetIids)(void* This, ULONG* iidCount, IID** iids);
    HRESULT (STDMETHODCALLTYPE* GetRuntimeClassName)(void* This, HSTRING* className);
    HRESULT (STDMETHODCALLTYPE* GetTrustLevel)(void* This, TrustLevel* trustLevel);
    HRESULT (STDMETHODCALLTYPE* Close)(void* This);
};
struct IClosableC { IClosableVtbl* lpVtbl; };

enum APCState {
    APCState_Closed = 0,
    APCState_Opened = 1
};

enum OpenResultStatus {
    OpenStatus_Success        = 0,
    OpenStatus_RequestTimeout = 1,
    OpenStatus_DeniedBySystem = 2,
    OpenStatus_UnknownFailure = 3
};

HSTRING MakeHString(const std::wstring& s) {
    HSTRING hs = nullptr;
    WindowsCreateString(s.c_str(), static_cast<UINT32>(s.size()), &hs);
    return hs;
}

bool ExtractGuidFromSelector(const std::wstring& selector, GUID& outGuid) {
    size_t pos = 0;
    while ((pos = selector.find(L'{', pos)) != std::wstring::npos) {
        size_t end = selector.find(L'}', pos);
        if (end != std::wstring::npos && end - pos - 1 == 36) {
            std::wstring guidStr = selector.substr(pos, end - pos + 1);
            if (SUCCEEDED(CLSIDFromString(guidStr.c_str(), &outGuid))) {
                return true;
            }
        }
        ++pos;
    }
    return false;
}

std::wstring FormatHResult(HRESULT hr) {
    wchar_t buf[32];
    swprintf(buf, 32, L"0x%08X", static_cast<unsigned>(hr));
    return buf;
}

// 轮询 WinRT IAsyncInfo 直到非 Started 状态，超时或被中止时均调用 Cancel() 避免孤儿任务
template <typename TAsync>
bool WaitForAsyncInfo(TAsync* asyncObj, std::atomic<bool>& stopFlag, int maxWaitMs,
                      AsyncStatus* outStatus, HRESULT* outErrorCode) {
    if (outStatus) *outStatus = Error;
    if (outErrorCode) *outErrorCode = E_FAIL;
    if (!asyncObj) return false;

    IAsyncInfo* info = nullptr;
    HRESULT hrQi = asyncObj->lpVtbl->QueryInterface(asyncObj, __uuidof(IAsyncInfo),
                                                    reinterpret_cast<void**>(&info));
    if (FAILED(hrQi) || !info) {
        if (outErrorCode) *outErrorCode = hrQi;
        return false;
    }

    AsyncStatus st = Started;
    HRESULT err = S_OK;
    const int stepMs = 40;
    const int maxSteps = std::max(1, maxWaitMs / stepMs);

    for (int i = 0; i < maxSteps; ++i) {
        if (stopFlag.load()) {
            info->Cancel();
            info->Release();
            if (outStatus) *outStatus = Canceled;
            if (outErrorCode) *outErrorCode = HRESULT_FROM_WIN32(ERROR_CANCELLED);
            return false;
        }
        HRESULT hrSt = info->get_Status(&st);
        if (FAILED(hrSt)) {
            info->Release();
            if (outStatus) *outStatus = Error;
            if (outErrorCode) *outErrorCode = hrSt;
            return false;
        }
        if (st != Started) break;
        Sleep(stepMs);
    }

    if (st == Started) {
        // 超时后主动取消，防止底层异步操作悬空
        info->Cancel();
        info->Release();
        if (outStatus) *outStatus = Started;
        if (outErrorCode) *outErrorCode = HRESULT_FROM_WIN32(WAIT_TIMEOUT);
        return false;
    }

    if (st == Error) {
        info->get_ErrorCode(&err);
    }
    info->Release();

    if (outStatus) *outStatus = st;
    if (outErrorCode) *outErrorCode = err;
    return st == Completed;
}

void CloseAndReleaseConnection(IAudioPlaybackConnection* conn) {
    if (!conn) return;
    void* closable = nullptr;
    if (SUCCEEDED(conn->lpVtbl->QueryInterface(conn, kIID_IClosable, &closable)) && closable) {
        static_cast<IClosableC*>(closable)->lpVtbl->Close(closable);
        static_cast<IClosableC*>(closable)->lpVtbl->Release(closable);
    }
    conn->lpVtbl->Release(conn);
}

// 解析 BTHENUM 设备路径中的真实 48 位设备 MAC，明确跳过 {xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx} GUID 尾部
bool ParseHexMacFromPath(const std::wstring& pathLower, std::wstring& outFormatted, uint64_t& outU64) {
    int braceDepth = 0;
    for (size_t p = 0; p < pathLower.size(); ++p) {
        if (pathLower[p] == L'{') { ++braceDepth; continue; }
        if (pathLower[p] == L'}') { if (braceDepth > 0) --braceDepth; continue; }
        if (braceDepth > 0) continue;
        if (p + 12 > pathLower.size()) break;

        // 真实 MAC 在 PnP 实例 ID 中由 '&' 或 '#' 引导（例如 &982f8612a5c3_c00000000），非十六进制紧邻
        wchar_t prev = (p > 0) ? pathLower[p - 1] : L'\0';
        if (prev != L'&' && prev != L'#') continue;

        bool isHex = true;
        for (int j = 0; j < 12; ++j) {
            if (!iswxdigit(pathLower[p + j])) {
                isHex = false;
                break;
            }
        }
        if (!isHex) continue;

        wchar_t next = (p + 12 < pathLower.size()) ? pathLower[p + 12] : L'\0';
        if (iswxdigit(next)) continue;

        std::wstring hex = pathLower.substr(p, 12);
        std::wstring formatted;
        uint64_t val = 0;
        for (int j = 0; j < 6; ++j) {
            if (j > 0) formatted += L':';
            wchar_t hi = towupper(hex[j * 2]);
            wchar_t lo = towupper(hex[j * 2 + 1]);
            formatted.push_back(hi);
            formatted.push_back(lo);

            auto hexVal = [](wchar_t ch) -> uint64_t {
                if (ch >= L'0' && ch <= L'9') return ch - L'0';
                return 10 + (towlower(ch) - L'a');
            };
            uint64_t byte = (hexVal(hi) << 4) | hexVal(lo);
            val = (val << 8) | byte;
        }
        outFormatted = formatted;
        outU64 = val;
        return true;
    }
    return false;
}

std::wstring ReadDeviceRegistryString(HDEVINFO hDevInfo, SP_DEVINFO_DATA* devInfo, DWORD prop) {
    DWORD regType = 0, reqBytes = 0;
    SetupDiGetDeviceRegistryPropertyW(hDevInfo, devInfo, prop, &regType, nullptr, 0, &reqBytes);
    if (reqBytes == 0 || reqBytes > 4096) return L"";
    const size_t chars = (reqBytes + sizeof(wchar_t) - 1) / sizeof(wchar_t);
    std::vector<wchar_t> buf(chars + 1, L'\0');
    if (SetupDiGetDeviceRegistryPropertyW(hDevInfo, devInfo, prop, &regType,
                                          reinterpret_cast<BYTE*>(buf.data()),
                                          static_cast<DWORD>(chars * sizeof(wchar_t)), nullptr) &&
        regType == REG_SZ) {
        return buf.data();
    }
    return L"";
}

} // namespace

BtAudioConnection::BtAudioConnection() = default;

BtAudioConnection::~BtAudioConnection() {
    SetStateCallback(nullptr);
    Disconnect();
}

void BtAudioConnection::SetStateCallback(StateCallback cb) {
    std::lock_guard<std::mutex> lk(cbMtx_);
    stateCb_ = std::move(cb);
}

bool BtAudioConnection::IsBluetoothRadioConnected(uint64_t addrU64, std::wstring* outName) {
    if (addrU64 == 0) return false;
    BLUETOOTH_DEVICE_INFO bdi{};
    bdi.dwSize = sizeof(bdi);
    bdi.Address.ullLong = addrU64;
    if (BluetoothGetDeviceInfo(nullptr, &bdi) == ERROR_SUCCESS) {
        if (outName && outName->empty() && bdi.szName[0] != L'\0') {
            *outName = bdi.szName;
        }
        return bdi.fConnected != FALSE;
    }
    return false;
}

std::vector<BtAudioDevice> BtAudioConnection::EnumerateDevices() {
    std::vector<BtAudioDevice> result;
    HRESULT hrInit = RoInitialize(RO_INIT_MULTITHREADED);
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE) {
        return result;
    }
    const bool needUninit = SUCCEEDED(hrInit);

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAudioPlaybackConnectionStatics* statics = nullptr;
    HRESULT hr = RoGetActivationFactory(className, kIID_IAudioPlaybackConnectionStatics,
                                        reinterpret_cast<void**>(&statics));
    WindowsDeleteString(className);
    if (FAILED(hr) || !statics) {
        if (needUninit) RoUninitialize();
        return result;
    }

    HSTRING selector = nullptr;
    hr = statics->lpVtbl->GetDeviceSelector(statics, &selector);
    statics->lpVtbl->Release(statics);
    if (FAILED(hr) || !selector) {
        if (needUninit) RoUninitialize();
        return result;
    }

    UINT32 len = 0;
    PCWSTR selectorStr = WindowsGetStringRawBuffer(selector, &len);
    std::wstring selectorW(selectorStr ? selectorStr : L"", len);
    WindowsDeleteString(selector);

    GUID interfaceGuid{};
    if (!ExtractGuidFromSelector(selectorW, interfaceGuid)) {
        if (needUninit) RoUninitialize();
        return result;
    }

    HDEVINFO hDevInfo = SetupDiGetClassDevsW(&interfaceGuid, nullptr, nullptr,
                                             DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (hDevInfo != INVALID_HANDLE_VALUE) {
        SP_DEVICE_INTERFACE_DATA ifData{};
        ifData.cbSize = sizeof(ifData);

        for (DWORD i = 0; SetupDiEnumDeviceInterfaces(hDevInfo, nullptr, &interfaceGuid, i, &ifData); ++i) {
            DWORD requiredSize = 0;
            SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, nullptr, 0, &requiredSize, nullptr);
            if (requiredSize < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;

            std::vector<BYTE> detailBuf(requiredSize);
            auto* pDetail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detailBuf.data());
            pDetail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

            SP_DEVINFO_DATA devInfo{};
            devInfo.cbSize = sizeof(devInfo);
            if (!SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, pDetail, requiredSize,
                                                  &requiredSize, &devInfo)) {
                continue;
            }

            std::wstring devicePath = pDetail->DevicePath;
            std::wstring pathLower = devicePath;
            for (auto& c : pathLower) c = towlower(c);

            if (pathLower.find(L"bthenum") == std::wstring::npos) continue;
            if (pathLower.size() < 4 || pathLower.compare(pathLower.size() - 4, 4, L"\\snk") != 0) continue;

            BtAudioDevice dev;
            dev.id = devicePath;
            dev.name = ReadDeviceRegistryString(hDevInfo, &devInfo, SPDRP_FRIENDLYNAME);
            if (dev.name.empty()) {
                dev.name = ReadDeviceRegistryString(hDevInfo, &devInfo, SPDRP_DEVICEDESC);
            }
            ParseHexMacFromPath(pathLower, dev.btAddr, dev.addrU64);
            dev.btRadioConnected = IsBluetoothRadioConnected(dev.addrU64, &dev.name);
            if (dev.name.empty()) dev.name = dev.btAddr.empty() ? L"未知蓝牙设备" : dev.btAddr;

            result.push_back(std::move(dev));
        }

        SetupDiDestroyDeviceInfoList(hDevInfo);
    }

    // 优先把当前蓝牙无线已连接的设备排在前面
    std::stable_sort(result.begin(), result.end(), [](const BtAudioDevice& a, const BtAudioDevice& b) {
        return a.btRadioConnected && !b.btRadioConnected;
    });

    if (needUninit) RoUninitialize();
    return result;
}

bool BtAudioConnection::Connect(const std::wstring& deviceId) {
    if (deviceId.empty()) return false;
    if (connected_.load() || connecting_.load()) return false;

    shouldStop_.store(true);
    if (connectTh_.joinable()) connectTh_.join();
    shouldStop_.store(false);

    connecting_.store(true);
    Notify(app::ConnState::Connecting, L"正在初始化蓝牙音频通道…");

    connectTh_ = std::thread([this, deviceId]() { ConnectThread(deviceId); });
    return true;
}

void BtAudioConnection::Disconnect() {
    shouldStop_.store(true);
    if (connectTh_.joinable()) connectTh_.join();
    connected_.store(false);
    connecting_.store(false);
}

void BtAudioConnection::Notify(app::ConnState st, const std::wstring& detail) {
    StateCallback cbCopy;
    {
        std::lock_guard<std::mutex> lk(cbMtx_);
        cbCopy = stateCb_;
    }
    if (cbCopy) cbCopy(st, detail);
}

void BtAudioConnection::ConnectThread(std::wstring deviceId) {
    HRESULT hrInit = RoInitialize(RO_INIT_MULTITHREADED);
    const bool needUninit = SUCCEEDED(hrInit);
    if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE) {
        connecting_.store(false);
        if (!shouldStop_.load()) {
            Notify(app::ConnState::Disconnected, L"WinRT 初始化失败 (" + FormatHResult(hrInit) + L")");
        }
        return;
    }

    auto failAndExit = [&](const std::wstring& reason, IAudioPlaybackConnection* connToClose) {
        CloseAndReleaseConnection(connToClose);
        connected_.store(false);
        connecting_.store(false);
        if (!shouldStop_.load()) {
            Notify(app::ConnState::Disconnected, reason);
        }
        if (needUninit) RoUninitialize();
    };

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAudioPlaybackConnectionStatics* statics = nullptr;
    HRESULT hr = RoGetActivationFactory(className, kIID_IAudioPlaybackConnectionStatics,
                                        reinterpret_cast<void**>(&statics));
    WindowsDeleteString(className);
    if (FAILED(hr) || !statics) {
        failAndExit(L"系统不支持 AudioPlaybackConnection (" + FormatHResult(hr) + L")", nullptr);
        return;
    }

    HSTRING hsDevId = MakeHString(deviceId);
    IAudioPlaybackConnection* conn = nullptr;
    hr = statics->lpVtbl->TryCreateFromId(statics, hsDevId, reinterpret_cast<void**>(&conn));
    WindowsDeleteString(hsDevId);
    statics->lpVtbl->Release(statics);
    if (FAILED(hr) || !conn) {
        failAndExit(L"找不到蓝牙音频接收端点，请确认设备已配对", nullptr);
        return;
    }

    if (shouldStop_.load()) {
        failAndExit(L"", conn);
        return;
    }

    // 1. 异步启动监听 (StartAsync)
    IAsyncActionWinRT* startOp = nullptr;
    hr = conn->lpVtbl->StartAsync(conn, &startOp);
    if (FAILED(hr) || !startOp) {
        failAndExit(L"启动 A2DP 监听失败 (" + FormatHResult(hr) + L")", conn);
        return;
    }

    AsyncStatus asyncSt = Started;
    HRESULT asyncErr = S_OK;
    bool startOk = WaitForAsyncInfo(startOp, shouldStop_, 10000, &asyncSt, &asyncErr);
    if (startOk) {
        HRESULT resHr = startOp->lpVtbl->GetResults(startOp);
        if (FAILED(resHr)) {
            startOk = false;
            asyncErr = resHr;
        }
    }
    startOp->lpVtbl->Release(startOp);

    if (!startOk || shouldStop_.load()) {
        failAndExit(L"无法开启蓝牙接收服务 (" + FormatHResult(asyncErr) + L")", conn);
        return;
    }

    // 2. 异步建立 A2DP 音频流连接 (OpenAsync)
    IAsyncOperationOpenResult* openOp = nullptr;
    hr = conn->lpVtbl->OpenAsync(conn, &openOp);
    if (FAILED(hr) || !openOp) {
        failAndExit(L"发起音频通道失败 (" + FormatHResult(hr) + L")", conn);
        return;
    }

    asyncSt = Started;
    asyncErr = S_OK;
    bool openDone = WaitForAsyncInfo(openOp, shouldStop_, 15000, &asyncSt, &asyncErr);
    if (!openDone || shouldStop_.load()) {
        openOp->lpVtbl->Release(openOp);
        std::wstring msg = (asyncSt == Started)
            ? L"连接超时，请确认手机已在蓝牙设置中连接此电脑"
            : L"建立音频通道失败 (" + FormatHResult(asyncErr) + L")";
        failAndExit(msg, conn);
        return;
    }

    IAudioPlaybackConnectionOpenResult* openRes = nullptr;
    hr = openOp->lpVtbl->GetResults(openOp, &openRes);
    openOp->lpVtbl->Release(openOp);

    int openStatus = OpenStatus_UnknownFailure;
    HRESULT extErr = hr;
    if (SUCCEEDED(hr) && openRes) {
        openRes->lpVtbl->get_Status(openRes, &openStatus);
        HRESULT tmpExt = S_OK;
        if (SUCCEEDED(openRes->lpVtbl->get_ExtendedError(openRes, &tmpExt))) extErr = tmpExt;
        openRes->lpVtbl->Release(openRes);
    }

    int apcState = APCState_Closed;
    conn->lpVtbl->get_State(conn, &apcState);

    if (openStatus != OpenStatus_Success || apcState != APCState_Opened) {
        std::wstring msg;
        switch (openStatus) {
        case OpenStatus_RequestTimeout:
            msg = L"手机响应超时，请解锁手机或重新切换蓝牙";
            break;
        case OpenStatus_DeniedBySystem:
            msg = L"系统拒绝连接（设备未连接或被其他应用占用）";
            break;
        default:
            msg = L"音频通道未能打开 (" + FormatHResult(extErr) + L")";
            break;
        }
        failAndExit(msg, conn);
        return;
    }

    connecting_.store(false);
    connected_.store(true);
    Notify(app::ConnState::Connected, L"A2DP 音频通道已打开");

    // 3. 保活并持续监控状态（每 250ms 检查 State）
    while (!shouldStop_.load()) {
        int curState = APCState_Closed;
        if (FAILED(conn->lpVtbl->get_State(conn, &curState)) || curState != APCState_Opened) {
            if (!shouldStop_.load()) {
                connected_.store(false);
                Notify(app::ConnState::Disconnected, L"手机端已断开蓝牙音频连接");
            }
            break;
        }
        Sleep(250);
    }

    CloseAndReleaseConnection(conn);
    connected_.store(false);
    connecting_.store(false);
    if (needUninit) RoUninitialize();
}

} // namespace bt_audio

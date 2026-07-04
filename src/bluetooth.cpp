#include "bluetooth.h"
#include <bluetoothapis.h>
#include <bthdef.h>
#include <bthsdpdef.h>
#pragma comment(lib, "bthprops.lib")
#pragma comment(lib, "bluetoothapis.lib")

namespace bt {

// GUID for A2DP sink service (Advanced Audio Distribution)
// {0000110A-0000-1000-8000-00805F9B34FB} - Audio Sink
static const GUID A2DP_SINK_GUID = {
    0x0000110A, 0x0000, 0x1000,
    { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };

// A2DP Source {0000110B}
static const GUID A2DP_SOURCE_GUID = {
    0x0000110B, 0x0000, 0x1000,
    { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };

BluetoothManager::BluetoothManager() {}

BluetoothManager::~BluetoothManager() {
    scanning_ = false;
    if (scanTh_.joinable()) scanTh_.join();
}

bool BluetoothManager::IsAvailable() {
    HANDLE hRadio = nullptr;
    BLUETOOTH_FIND_RADIO_PARAMS params{};
    params.dwSize = sizeof(params);
    HBLUETOOTH_RADIO_FIND hFind = BluetoothFindFirstRadio(&params, &hRadio);
    if (!hFind) return false;
    CloseHandle(hRadio);
    BluetoothFindRadioClose(hFind);
    return true;
}

bool BluetoothManager::StartScan(HWND notifyWnd) {
    if (scanning_) return false;
    scanning_ = true;
    if (scanTh_.joinable()) scanTh_.join();
    scanTh_ = std::thread([this, notifyWnd]() { ScanThread(notifyWnd); });
    return true;
}

void BluetoothManager::ScanThread(HWND wnd) {
    BLUETOOTH_DEVICE_SEARCH_PARAMS sp{};
    sp.dwSize = sizeof(sp);
    sp.fReturnAuthenticated = TRUE;     // 已配对设备
    sp.fReturnRemembered = TRUE;        // 已记住设备
    sp.fReturnUnknown = TRUE;           // 未知设备
    sp.fReturnConnected = TRUE;         // 已连接设备
    sp.fIssueInquiry = TRUE;            // 发起新查询
    sp.cTimeoutMultiplier = 4;          // 约 5.12 秒查询
    sp.hRadio = nullptr;                // 所有无线电

    DeviceList found;
    BLUETOOTH_DEVICE_INFO info{};
    info.dwSize = sizeof(info);
    HBLUETOOTH_DEVICE_FIND hFind = BluetoothFindFirstDevice(&sp, &info);

    if (hFind) {
        do {
            app::BluetoothDevice d;
            d.addressU64 = info.Address.ullLong;
            d.address = app::AddressToString(info.Address.ullLong);
            d.name = info.szName;
            d.connected = info.fConnected != FALSE;

            // 检查 A2DP 服务
            d.a2dpSupported = false;
            HANDLE hSvc = nullptr;
            if (info.fRemembered) {
                // 读取服务记录判断是否支持 A2DP
                DWORD svcCount = 0;
                DWORD sz = 0;
                if (ERROR_SUCCESS == BluetoothEnumerateInstalledServices(
                    nullptr, &info, &svcCount, nullptr) && svcCount > 0) {
                    std::vector<GUID> guids(svcCount);
                    sz = svcCount * sizeof(GUID);
                    if (ERROR_SUCCESS == BluetoothEnumerateInstalledServices(
                        nullptr, &info, &svcCount, guids.data())) {
                        for (auto& g : guids) {
                            if (g == A2DP_SINK_GUID || g == A2DP_SOURCE_GUID) {
                                d.a2dpSupported = true;
                                break;
                            }
                        }
                    }
                }
            }

            found.push_back(d);
            if (wnd) PostMessage(wnd, app::WM_BT_DEVICE_FOUND, 0,
                reinterpret_cast<LPARAM>(new app::BluetoothDevice(d)));
        } while (BluetoothFindNextDevice(hFind, &info));
        BluetoothFindDeviceClose(hFind);
    }

    {
        std::lock_guard<std::mutex> lk(mtx_);
        devices_ = std::move(found);
    }
    scanning_ = false;
    if (wnd) PostMessage(wnd, app::WM_BT_SCAN_DONE, 0, 0);
}

bool BluetoothManager::EnableAudioSink() {
    // 让 Windows 接受来自手机的 A2DP 音频流
    // Windows 10/11 默认已支持作为 A2DP Sink
    // 这里仅触发连接，实际 sink 由系统蓝牙服务管理
    return true;
}

bool BluetoothManager::Connect(const std::wstring& address) {
    uint64_t addr = app::StringToAddress(address);
    if (addr == 0) return false;

    SetState(ConnState::Connecting, address);

    BLUETOOTH_DEVICE_INFO info{};
    info.dwSize = sizeof(info);
    info.Address.ullLong = addr;
    info.fAuthenticated = FALSE;

    DWORD err = BluetoothGetDeviceInfo(nullptr, &info);
    if (err != ERROR_SUCCESS) {
        app::Log(L"BluetoothGetDeviceInfo failed: %lu", err);
        SetState(ConnState::Failed, address);
        return false;
    }

    // 若未配对，先配对
    if (!info.fAuthenticated) {
        BLUETOOTH_AUTHENTICATE_RESPONSE resp{};
        resp.authMethod = BLUETOOTH_AUTHENTICATION_METHOD_NUMERIC_COMPARISON;
        resp.bthAddressRemote = addr;
        resp.dwSize = sizeof(resp);
        // 尝试无 PIN 配对
        err = BluetoothAuthenticateDeviceEx(nullptr, nullptr, &info, nullptr,
            MITMProtectionNotRequired);
        if (err != ERROR_SUCCESS && err != ERROR_NO_MORE_ITEMS) {
            app::Log(L"Pairing failed: %lu", err);
            SetState(ConnState::Failed, address);
            return false;
        }
    }

    // 建立服务连接（系统会自动连接 A2DP Profile）
    // 通过注册 A2DP 服务触发系统连接
    HANDLE hSvc = nullptr;
    DWORD svcErr = BluetoothSetServiceState(nullptr, &info, &A2DP_SINK_GUID,
        BLUETOOTH_SERVICE_ENABLE);
    app::Log(L"BluetoothSetServiceState A2DP sink: %lu", svcErr);

    // 同时启用 AVRCP
    static const GUID AVRCP_CT = {
        0x0000110F, 0x0000, 0x1000,
        { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };
    BluetoothSetServiceState(nullptr, &info, &AVRCP_CT, BLUETOOTH_SERVICE_ENABLE);

    SetState(ConnState::Connected, address);
    return true;
}

bool BluetoothManager::Disconnect() {
    if (connectedAddr_.empty()) return true;
    SetState(ConnState::Disconnecting);
    uint64_t addr = app::StringToAddress(connectedAddr_);
    if (addr) {
        BLUETOOTH_DEVICE_INFO info{};
        info.dwSize = sizeof(info);
        info.Address.ullLong = addr;
        BluetoothGetDeviceInfo(nullptr, &info);
        BluetoothSetServiceState(nullptr, &info, &A2DP_SINK_GUID,
            BLUETOOTH_SERVICE_DISABLE);
        static const GUID AVRCP_CT = {
            0x0000110F, 0x0000, 0x1000,
            { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };
        BluetoothSetServiceState(nullptr, &info, &AVRCP_CT,
            BLUETOOTH_SERVICE_DISABLE);
    }
    SetState(ConnState::Disconnected);
    return true;
}

BluetoothManager::DeviceList BluetoothManager::GetDevices() {
    std::lock_guard<std::mutex> lk(mtx_);
    return devices_;
}

std::wstring BluetoothManager::GetConnectedAddress() const {
    return connectedAddr_;
}

void BluetoothManager::SetState(ConnState s, const std::wstring& addr) {
    state_ = s;
    if (s == ConnState::Connected) connectedAddr_ = addr;
    else if (s == ConnState::Disconnected) connectedAddr_.clear();
}

} // namespace bt

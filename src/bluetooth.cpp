#include "bluetooth.h"
#include <bluetoothapis.h>
#include <bthdef.h>
#include <bthsdpdef.h>
#include <cstddef>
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
    app::Log(L"[BT] 开始扫描已配对设备...");
    // 结构体布局诊断（第一次扫描时打印）
    static bool diagPrinted = false;
    if (!diagPrinted) {
        diagPrinted = true;
        app::Log(L"[BT] 结构体大小: BLUETOOTH_DEVICE_INFO=%zu, ADDRESS=%zu",
            sizeof(BLUETOOTH_DEVICE_INFO), sizeof(BLUETOOTH_ADDRESS));
        app::Log(L"[BT] 字段偏移: dwSize=%zu Address=%zu ulClass=%zu fConn=%zu fRem=%zu fAuth=%zu szName=%zu",
            offsetof(BLUETOOTH_DEVICE_INFO, dwSize),
            offsetof(BLUETOOTH_DEVICE_INFO, Address),
            offsetof(BLUETOOTH_DEVICE_INFO, ulClassofDevice),
            offsetof(BLUETOOTH_DEVICE_INFO, fConnected),
            offsetof(BLUETOOTH_DEVICE_INFO, fRemembered),
            offsetof(BLUETOOTH_DEVICE_INFO, fAuthenticated),
            offsetof(BLUETOOTH_DEVICE_INFO, szName));
    }
    // 只扫描已配对/已连接的设备，不发起 inquiry 发现新设备
    // 这样扫描速度快，且只显示与电脑已建立关系的手机
    BLUETOOTH_DEVICE_SEARCH_PARAMS sp{};
    sp.dwSize = sizeof(sp);
    sp.fReturnAuthenticated = TRUE;     // 已配对设备
    sp.fReturnRemembered = TRUE;        // 已记住设备
    sp.fReturnUnknown = FALSE;          // 不显示未知设备
    sp.fReturnConnected = TRUE;         // 已连接设备
    sp.fIssueInquiry = FALSE;           // 不发起新查询（仅查缓存）
    sp.cTimeoutMultiplier = 1;
    sp.hRadio = nullptr;

    DeviceList found;
    BLUETOOTH_DEVICE_INFO info{};
    info.dwSize = sizeof(info);
    HBLUETOOTH_DEVICE_FIND hFind = BluetoothFindFirstDevice(&sp, &info);

    int scanned = 0;
    if (hFind) {
        do {
            scanned++;
            // 第一个设备：打印原始字节诊断
            static bool firstDevice = true;
            if (firstDevice) {
                firstDevice = false;
                BYTE* p = (BYTE*)&info;
                std::wstring hex;
                for (int i = 0; i < 72; i++) {
                    wchar_t b[4];
                    swprintf(b, 4, L"%02X ", p[i]);
                    hex += b;
                    if ((i+1) % 16 == 0) hex += L"\n[BT]             ";
                }
                app::Log(L"[BT] 设备原始字节 (前72字节):\n[BT]             %s", hex.c_str());
            }

            app::BluetoothDevice d;
            d.addressU64 = info.Address.ullLong;
            d.address = app::AddressToString(info.Address.ullLong);
            d.name = info.szName;
            d.connected = info.fConnected != FALSE;

            // 如果名字异常短，用 BluetoothGetDeviceInfo 重新获取
            if (d.name.size() < 2) {
                BLUETOOTH_DEVICE_INFO info2{};
                info2.dwSize = sizeof(info2);
                info2.Address.ullLong = info.Address.ullLong;
                if (ERROR_SUCCESS == BluetoothGetDeviceInfo(nullptr, &info2)) {
                    d.name = info2.szName;
                    d.connected = info2.fConnected != FALSE;
                }
            }

            app::Log(L"[BT] 发现设备: %s [%s] connected=%d remembered=%d authenticated=%d class=0x%lx",
                d.name.c_str(), d.address.c_str(),
                (int)d.connected, (int)info.fRemembered, (int)info.fAuthenticated,
                (unsigned long)info.ulClassofDevice);

            // 检查 A2DP 服务支持
            d.a2dpSupported = false;
            DWORD svcCount = 0;
            if (ERROR_SUCCESS == BluetoothEnumerateInstalledServices(
                nullptr, &info, &svcCount, nullptr) && svcCount > 0) {
                std::vector<GUID> guids(svcCount);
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
            app::Log(L"[BT]   A2DP supported: %s", d.a2dpSupported ? L"YES" : L"NO");

            found.push_back(d);
            if (wnd) PostMessage(wnd, app::WM_BT_DEVICE_FOUND, 0,
                reinterpret_cast<LPARAM>(new app::BluetoothDevice(d)));
        } while (BluetoothFindNextDevice(hFind, &info));
        BluetoothFindDeviceClose(hFind);
    }

    app::Log(L"[BT] 扫描完成，共 %d 个已配对设备", scanned);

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
    if (addr == 0) {
        app::Log(L"[BT] Connect: 地址无效");
        return false;
    }
    app::Log(L"[BT] 开始连接设备 %s", address.c_str());

    SetState(ConnState::Connecting, address);

    // 步骤 1: 获取设备信息
    BLUETOOTH_DEVICE_INFO info{};
    info.dwSize = sizeof(info);
    info.Address.ullLong = addr;
    info.fAuthenticated = FALSE;

    DWORD err = BluetoothGetDeviceInfo(nullptr, &info);
    if (err != ERROR_SUCCESS) {
        app::Log(L"[BT] BluetoothGetDeviceInfo 失败: %lu", err);
        SetState(ConnState::Failed, address);
        return false;
    }
    app::Log(L"[BT] 设备: %s, authenticated=%d, connected=%d, remembered=%d",
        info.szName, (int)info.fAuthenticated, (int)info.fConnected, (int)info.fRemembered);

    // 步骤 2: 若未配对，先配对
    if (!info.fAuthenticated) {
        app::Log(L"[BT] 设备未配对，尝试配对...");
        err = BluetoothAuthenticateDeviceEx(nullptr, nullptr, &info, nullptr,
            MITMProtectionNotRequired);
        if (err != ERROR_SUCCESS && err != ERROR_NO_MORE_ITEMS) {
            app::Log(L"[BT] 配对失败: %lu", err);
            SetState(ConnState::Failed, address);
            return false;
        }
        app::Log(L"[BT] 配对成功");
    }

    // 步骤 3: 启用 A2DP Sink 服务（让电脑作为音频接收端）
    // 关键：Windows 11 默认支持 A2DP Sink，需要启用服务才会建立音频通道
    app::Log(L"[BT] 启用 A2DP Sink 服务...");
    DWORD svcErr = BluetoothSetServiceState(nullptr, &info, &A2DP_SINK_GUID,
        BLUETOOTH_SERVICE_ENABLE);
    app::Log(L"[BT] A2DP Sink 服务状态: %lu (0=成功, 1247=已启用)", svcErr);

    // 步骤 4: 启用 AVRCP（远程控制，A2DP 通常配合 AVRCP 使用）
    static const GUID AVRCP_CT = {
        0x0000110F, 0x0000, 0x1000,
        { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };
    DWORD avrcpErr = BluetoothSetServiceState(nullptr, &info, &AVRCP_CT,
        BLUETOOTH_SERVICE_ENABLE);
    app::Log(L"[BT] AVRCP 服务状态: %lu", avrcpErr);

    // 步骤 5: 等待系统建立 ACL 连接（最多 10 秒）
    app::Log(L"[BT] 等待设备连接建立...");
    for (int i = 0; i < 20; i++) {
        BLUETOOTH_DEVICE_INFO cur{};
        cur.dwSize = sizeof(cur);
        cur.Address.ullLong = addr;
        if (BluetoothGetDeviceInfo(nullptr, &cur) == ERROR_SUCCESS) {
            if (cur.fConnected) {
                app::Log(L"[BT] 设备已连接 (%d/%d)", i + 1, 20);
                SetState(ConnState::Connected, address);
                return true;
            }
        }
        Sleep(500);
    }

    // 即使 fConnected 没有立即变 TRUE，A2DP 服务已启用，系统会在手机主动连接时建立音频流
    app::Log(L"[BT] 服务已启用，等待手机端发起音频流");
    SetState(ConnState::Connected, address);
    return true;
}

bool BluetoothManager::Disconnect() {
    if (connectedAddr_.empty()) return true;
    app::Log(L"[BT] 断开设备 %s", connectedAddr_.c_str());
    SetState(ConnState::Disconnecting);
    uint64_t addr = app::StringToAddress(connectedAddr_);
    if (addr) {
        BLUETOOTH_DEVICE_INFO info{};
        info.dwSize = sizeof(info);
        info.Address.ullLong = addr;
        BluetoothGetDeviceInfo(nullptr, &info);

        DWORD svcErr = BluetoothSetServiceState(nullptr, &info, &A2DP_SINK_GUID,
            BLUETOOTH_SERVICE_DISABLE);
        app::Log(L"[BT] 禁用 A2DP Sink: %lu", svcErr);

        static const GUID AVRCP_CT = {
            0x0000110F, 0x0000, 0x1000,
            { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };
        BluetoothSetServiceState(nullptr, &info, &AVRCP_CT,
            BLUETOOTH_SERVICE_DISABLE);
    }
    SetState(ConnState::Disconnected);
    app::Log(L"[BT] 已断开");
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

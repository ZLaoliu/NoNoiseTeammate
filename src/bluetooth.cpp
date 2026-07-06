#include "bluetooth.h"
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>
#include <bluetoothapis.h>
#include <bthdef.h>
#include <bthsdpdef.h>
#include <cstddef>
#include <sstream>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "bthprops.lib")
#pragma comment(lib, "bluetoothapis.lib")
#pragma comment(lib, "ole32.lib")

// 蓝牙设备接口 GUID
DEFINE_GUID(GUID_BLUETOOTH_DEVICE_INTERFACE,
    0xe0cbf06c, 0xcd8b, 0x4647,
    0xbb, 0x9a, 0x30, 0x67, 0x9d, 0xc8, 0x5b, 0xd6);

DEFINE_GUID(GUID_DEVINTERFACE_BLUETOOTH_HANDSFREE,
    0x2d7f3260, 0xf704, 0x4c1f,
    0xb3, 0x0b, 0x26, 0x90, 0x60, 0x34, 0x38, 0xcb);

DEFINE_GUID(GUID_DEVINTERFACE_BLUETOOTH_A2DP_SINK,
    0x351101f6, 0x65d3, 0x4d6c,
    0x93, 0x28, 0xbb, 0x63, 0x5d, 0xa0, 0x3c, 0x5a);

// A2DP Source 服务 GUID (0x110A) - 电脑作为音源
static const GUID A2DP_SOURCE_GUID = {
    0x0000110A, 0x0000, 0x1000,
    { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };

// A2DP Sink 服务 GUID (0x110B) - 电脑作为接收端
static const GUID A2DP_SINK_GUID = {
    0x0000110B, 0x0000, 0x1000,
    { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };

// AVRCP Controller 服务 GUID (0x110E)
static const GUID AVRCP_CT_GUID = {
    0x0000110E, 0x0000, 0x1000,
    { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };

// HFP Hands-Free 服务 GUID (0x111E)
static const GUID HFP_HF_GUID = {
    0x0000111E, 0x0000, 0x1000,
    { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };

// HSP Headset 服务 GUID (0x1108)
static const GUID HSP_HS_GUID = {
    0x00001108, 0x0000, 0x1000,
    { 0x80, 0x00, 0x00, 0x80, 0x5F, 0x9B, 0x34, 0xFB } };

static const wchar_t* GuidToServiceName(const GUID& g) {
    if (g == A2DP_SOURCE_GUID) return L"A2DP Source (0x110A)";
    if (g == A2DP_SINK_GUID) return L"A2DP Sink (0x110B)";
    if (g == AVRCP_CT_GUID) return L"AVRCP Controller (0x110E)";
    if (g == HFP_HF_GUID) return L"HFP Hands-Free (0x111E)";
    if (g == HSP_HS_GUID) return L"HSP Headset (0x1108)";
    return L"未知服务";
}

namespace bt {

BluetoothManager::BluetoothManager() {}

BluetoothManager::~BluetoothManager() {
    if (scanTh_.joinable()) {
        scanning_ = false;
        scanTh_.join();
    }
}

bool BluetoothManager::Init() {
    BLUETOOTH_FIND_RADIO_PARAMS params{};
    params.dwSize = sizeof(params);
    HANDLE hRadio = nullptr;
    HBLUETOOTH_RADIO_FIND hFind = BluetoothFindFirstRadio(&params, &hRadio);
    if (hFind != nullptr) {
        CloseHandle(hRadio);
        BluetoothFindRadioClose(hFind);
        available_ = true;
        DiagnoseAudioProfiles();
        app::Log(L"[BT] 蓝牙适配器就绪");
        return true;
    }

    DWORD err1 = GetLastError();
    app::Log(L"[BT] BluetoothFindFirstRadio 失败: %lu", err1);

    GUID BTHPORT_GUID = {
        0x85a3919e, 0x0281, 0x462f,
        { 0x92, 0x2e, 0xf8, 0xd0, 0x66, 0x94, 0x4b, 0x43 } };

    HDEVINFO hDevInfo = SetupDiGetClassDevsW(&BTHPORT_GUID,
        nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (hDevInfo != INVALID_HANDLE_VALUE) {
        SP_DEVICE_INTERFACE_DATA diData{};
        diData.cbSize = sizeof(diData);
        bool found = false;
        for (DWORD i = 0; SetupDiEnumDeviceInterfaces(hDevInfo, nullptr,
            &BTHPORT_GUID, i, &diData); i++) {
            found = true;
            break;
        }
        SetupDiDestroyDeviceInfoList(hDevInfo);
        if (found) {
            available_ = true;
            DiagnoseAudioProfiles();
            app::Log(L"[BT] 蓝牙适配器就绪");
            return true;
        }
    }

    app::Log(L"[!] 未检测到蓝牙适配器");
    available_ = false;
    return false;
}

void BluetoothManager::DiagnoseAudioProfiles() {
    // 获取系统版本
    typedef LONG (WINAPI* RtlGetVersionPtr)(PRTL_OSVERSIONINFOW);
    HMODULE hMod = GetModuleHandleW(L"ntdll.dll");
    if (hMod) {
        RtlGetVersionPtr pfn = (RtlGetVersionPtr)GetProcAddress(hMod, "RtlGetVersion");
        if (pfn) {
            RTL_OSVERSIONINFOW vi{};
            vi.dwOSVersionInfoSize = sizeof(vi);
            if (pfn(&vi) == 0) {
                app::Log(L"[BT] 系统版本: %lu.%lu (build %lu)",
                    vi.dwMajorVersion, vi.dwMinorVersion, vi.dwBuildNumber);
            }
        }
    }

    // 检查系统中已注册的蓝牙音频设备接口
    GUID profiles[] = {
        GUID_DEVINTERFACE_BLUETOOTH_A2DP_SINK,
        GUID_DEVINTERFACE_BLUETOOTH_HANDSFREE,
    };
    const wchar_t* names[] = {
        L"A2DP Sink",
        L"HFP Hands-Free",
    };

    for (int p = 0; p < 2; p++) {
        HDEVINFO hDevInfo = SetupDiGetClassDevsW(&profiles[p],
            nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE | DIGCF_ALLCLASSES);
        if (hDevInfo != INVALID_HANDLE_VALUE) {
            SP_DEVICE_INTERFACE_DATA diData{};
            diData.cbSize = sizeof(diData);
            int count = 0;
            for (DWORD i = 0; SetupDiEnumDeviceInterfaces(hDevInfo, nullptr,
                &profiles[p], i, &diData); i++) {
                count++;
            }
            SetupDiDestroyDeviceInfoList(hDevInfo);
            if (count > 0) {
                app::Log(L"[BT] 系统已安装 %ls: %d 个", names[p], count);
            } else {
                app::Log(L"[BT] 系统未安装 %ls 驱动", names[p]);
            }
        }
    }

    // 检查蓝牙适配器信息
    BLUETOOTH_FIND_RADIO_PARAMS params{};
    params.dwSize = sizeof(params);
    HANDLE hRadio = nullptr;
    HBLUETOOTH_RADIO_FIND hFind = BluetoothFindFirstRadio(&params, &hRadio);
    if (hFind != nullptr) {
        BLUETOOTH_RADIO_INFO info{};
        info.dwSize = sizeof(info);
        if (BluetoothGetRadioInfo(hRadio, &info) == ERROR_SUCCESS) {
            app::Log(L"[BT] 适配器: %ls (厂商: 0x%04X)", info.szName, info.manufacturer);
        }
        CloseHandle(hRadio);
        BluetoothFindRadioClose(hFind);
    }

    // 检查设置应用的蓝牙音频功能是否可用
    // 通过检查注册表中是否有相关的功能注册
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\bluetooth",
        0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        RegCloseKey(hKey);
    }
}

// 从 SPDRP 属性读取字符串
static std::wstring GetDevPropStr(HDEVINFO hDevInfo, PSP_DEVINFO_DATA devData, DWORD prop) {
    DWORD bufSize = 0;
    SetupDiGetDeviceRegistryPropertyW(hDevInfo, devData, prop, nullptr,
        nullptr, 0, &bufSize);
    if (bufSize == 0) return L"";
    std::vector<wchar_t> buf(bufSize / 2 + 2);
    if (SetupDiGetDeviceRegistryPropertyW(hDevInfo, devData, prop, nullptr,
        (PBYTE)buf.data(), bufSize, nullptr)) {
        return std::wstring(buf.data());
    }
    return L"";
}

// 从设备实例路径中提取蓝牙地址（从 BTHENUM 设备实例路径）
static uint64_t ExtractBtAddress(const std::wstring& instanceId) {
    // 格式类似: BTHENUM\{GUID}\_VID&PID_...&BT_MAC_001122334455
    // 或: BTH\LOCAL_MACHINE\AA_BB_CC_DD_EE_FF
    uint64_t addr = 0;
    size_t pos = 0;
    while ((pos = instanceId.find_first_of(L"0123456789ABCDEFabcdef", pos)) != std::wstring::npos) {
        // 尝试找到 12 位连续的十六进制（MAC 地址）
        size_t start = pos;
        while (pos < instanceId.size() &&
               ((instanceId[pos] >= L'0' && instanceId[pos] <= L'9') ||
                (instanceId[pos] >= L'A' && instanceId[pos] <= L'F') ||
                (instanceId[pos] >= L'a' && instanceId[pos] <= L'f'))) {
            pos++;
        }
        if (pos - start >= 12) {
            // 解析 12 位十六进制
            uint64_t val = 0;
            for (size_t i = start; i < start + 12 && i < instanceId.size(); i++) {
                wchar_t c = instanceId[i];
                val <<= 4;
                if (c >= L'0' && c <= L'9') val |= (c - L'0');
                else if (c >= L'A' && c <= L'F') val |= (c - L'A' + 10);
                else if (c >= L'a' && c <= L'f') val |= (c - L'a' + 10);
            }
            // 排除全 0
            if (val != 0) {
                addr = val;
                break;
            }
        }
        if (pos == start) pos++;
    }
    return addr;
}

bool BluetoothManager::StartScan(HWND notifyWnd) {
    if (scanning_) return false;
    scanning_ = true;
    if (scanTh_.joinable()) scanTh_.join();
    scanTh_ = std::thread([this, notifyWnd]() { ScanThread(notifyWnd); });
    return true;
}

app::DeviceList BluetoothManager::GetDevices() {
    std::lock_guard<std::mutex> lk(mtx_);
    return devices_;
}

void BluetoothManager::SetState(ConnState s, const std::wstring& id) {
    state_ = s;
}

void BluetoothManager::ScanThread(HWND wnd) {
    app::Log(L"[BT] 开始扫描已配对蓝牙设备...");

    app::DeviceList found;

    BLUETOOTH_DEVICE_SEARCH_PARAMS sp{};
    sp.dwSize = sizeof(sp);
    sp.fReturnAuthenticated = TRUE;   // 已配对（已认证）的设备
    sp.fReturnRemembered = TRUE;      // 已记住的设备
    sp.fReturnConnected = TRUE;       // 已连接的设备
    sp.fReturnUnknown = FALSE;
    sp.fIssueInquiry = FALSE;         // 不发起新查询
    sp.cTimeoutMultiplier = 0;

    BLUETOOTH_DEVICE_INFO info{};
    info.dwSize = sizeof(info);

    HBLUETOOTH_DEVICE_FIND hFind = BluetoothFindFirstDevice(&sp, &info);
    if (hFind == nullptr) {
        DWORD err = GetLastError();
        app::Log(L"[BT] 未找到已配对设备 (err=%lu)", err);
        scanning_ = false;
        if (wnd) PostMessage(wnd, app::WM_BT_SCAN_DONE, 0, 0);
        return;
    }

    int count = 0;
    do {
        app::BluetoothDevice d;
        d.addressU64 = info.Address.ullLong;
        d.address = app::AddressToString(info.Address.ullLong);
        d.name = info.szName;
        d.connected = info.fConnected ? true : false;
        // ulClassofDevice 的高5位是 Major Service Class
        // bit 21 (0x200000) = Audio
        d.a2dpSupported = (info.ulClassofDevice & 0x200000) != 0;

        app::Log(L"[BT] 发现设备[%d]: %ls [addr=%ls] connected=%d authenticated=%d remembered=%d class=0x%x",
            count, d.name.c_str(), d.address.c_str(),
            (int)info.fConnected, (int)info.fAuthenticated, (int)info.fRemembered,
            (unsigned)info.ulClassofDevice);

        found.push_back(d);
        if (wnd) PostMessage(wnd, app::WM_BT_DEVICE_FOUND, 0,
            reinterpret_cast<LPARAM>(new app::BluetoothDevice(d)));
        count++;
    } while (BluetoothFindNextDevice(hFind, &info));

    BluetoothFindDeviceClose(hFind);

    app::Log(L"[BT] 扫描完成，共 %d 个已配对设备", count);

    {
        std::lock_guard<std::mutex> lk(mtx_);
        devices_ = std::move(found);
    }
    scanning_ = false;
    if (wnd) PostMessage(wnd, app::WM_BT_SCAN_DONE, 0, 0);
}

bool BluetoothManager::Connect(const std::wstring& addrStr) {
    if (addrStr.empty()) return false;
    app::Log(L"[BT] 正在连接: %ls", addrStr.c_str());
    SetState(ConnState::Connecting, addrStr);

    uint64_t addr = app::StringToAddress(addrStr);
    if (addr == 0) {
        app::Log(L"[BT] 无效地址");
        SetState(ConnState::Failed, addrStr);
        return false;
    }

    BLUETOOTH_DEVICE_INFO info{};
    info.dwSize = sizeof(info);
    info.Address.ullLong = addr;

    if (BluetoothGetDeviceInfo(nullptr, &info) != ERROR_SUCCESS) {
        app::Log(L"[BT] 获取设备信息失败");
        SetState(ConnState::Failed, addrStr);
        return false;
    }

    app::Log(L"[BT] 设备: %ls", info.szName);

    // 如果设备未连接，尝试配对认证
    if (!info.fConnected) {
        app::Log(L"[BT] 正在建立连接...");
        DWORD authErr = BluetoothAuthenticateDevice(nullptr, nullptr, &info, nullptr, 0);
        app::Log(L"[BT] 认证结果: %lu", authErr);
    }

    // A2DP Sink 由纯软件 L2CP 实现，不需要 BluetoothSetServiceState
    // 手机端需要主动连接电脑的 A2DP Sink 服务
    app::Log(L"[BT] A2DP Sink 由软件实现，等待手机主动连接");

    connectedId_ = addrStr;
    SetState(ConnState::Connected, addrStr);
    return true;
}

bool BluetoothManager::Disconnect() {
    if (connectedId_.empty()) return true;
    app::Log(L"[BT] 断开设备: %ls", connectedId_.c_str());
    SetState(ConnState::Disconnecting);

    // A2DP Sink 断开由 A2dpSink::Stop() 处理
    connectedId_.clear();
    SetState(ConnState::Disconnected);
    app::Log(L"[BT] 已断开");
    return true;
}

} // namespace bt

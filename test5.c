// test5.c - 测试连接对象的接口和方法
#include <windows.h>
#include <roapi.h>
#include <inspectable.h>
#include <winstring.h>
#include <setupapi.h>
#include <initguid.h>
#include <cfgmgr32.h>
#include <stdio.h>

DEFINE_GUID(KSCATEGORY_AUDIO,
    0x6994AD04, 0x93EF, 0x11D0, 0xA3, 0xCC, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96);

// IAudioPlaybackConnectionStatics vtbl
typedef struct IAPCStaticsVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG (STDMETHODCALLTYPE *Release)(void* This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(void* This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void* This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void* This, TrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *GetDeviceSelector)(void* This, HSTRING* result);
    HRESULT (STDMETHODCALLTYPE *TryCreateFromId)(void* This, HSTRING deviceId, BOOLEAN* result, void** connection);
} IAPCStaticsVtbl;
typedef struct { IAPCStaticsVtbl* lpVtbl; } IAPCStatics;

static const IID IID_IAPCStatics =
    { 0xE60963A2, 0x69E6, 0x5FFC,
    { 0x9E, 0x13, 0x82, 0x4A, 0x85, 0x21, 0x3D, 0xAF } };

static HSTRING MakeHString(const wchar_t* s) {
    HSTRING hs = NULL;
    WindowsCreateString(s, (UINT32)wcslen(s), &hs);
    return hs;
}

// 通用函数指针类型
typedef HRESULT (STDMETHODCALLTYPE *GenericMethod0)(void*);
typedef HRESULT (STDMETHODCALLTYPE *GenericMethod1)(void*, void*);
typedef HRESULT (STDMETHODCALLTYPE *GenericMethod2)(void*, void*, void*);

static void PrintIids(void* obj, const wchar_t* name) {
    typedef HRESULT (STDMETHODCALLTYPE *GetIids_t)(void*, ULONG*, IID**);
    GetIids_t getIids = *(GetIids_t*)(*(void**)obj + 3 * sizeof(void*));
    ULONG iidCount = 0;
    IID* iids = NULL;
    if (SUCCEEDED(getIids(obj, &iidCount, &iids))) {
        wprintf(L"%ls 接口数: %d\n", name, iidCount);
        for (ULONG i = 0; i < iidCount; i++) {
            wprintf(L"  IID[%d]: %08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X\n",
                i, iids[i].Data1, iids[i].Data2, iids[i].Data3,
                iids[i].Data4[0], iids[i].Data4[1], iids[i].Data4[2], iids[i].Data4[3],
                iids[i].Data4[4], iids[i].Data4[5], iids[i].Data4[6], iids[i].Data4[7]);
        }
        CoTaskMemFree(iids);
    }
}

int main() {
    RoInitialize(RO_INIT_MULTITHREADED);

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);

    if (!statics) { printf("Failed to get statics\n"); return 1; }

    // 找到 A2DP SNK 设备路径
    wchar_t* devicePath = NULL;
    HDEVINFO hDevInfo = SetupDiGetClassDevsW(&KSCATEGORY_AUDIO, NULL, NULL,
        DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    SP_DEVICE_INTERFACE_DATA ifData;
    ifData.cbSize = sizeof(ifData);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(hDevInfo, NULL, &KSCATEGORY_AUDIO, i, &ifData); i++) {
        DWORD requiredSize = 0;
        SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, NULL, 0, &requiredSize, NULL);
        if (requiredSize == 0) continue;
        BYTE* buf = (BYTE*)malloc(requiredSize);
        SP_DEVICE_INTERFACE_DETAIL_DATA_W* pDetail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W*)buf;
        pDetail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA devInfo; devInfo.cbSize = sizeof(devInfo);
        if (SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, pDetail, requiredSize, &requiredSize, &devInfo)) {
            WCHAR friendlyName[256] = {0};
            DWORD regType=0, bytes=0;
            SetupDiGetDeviceRegistryPropertyW(hDevInfo, &devInfo, SPDRP_FRIENDLYNAME,
                &regType, (PBYTE)friendlyName, sizeof(friendlyName), &bytes);
            if (wcsstr(friendlyName, L"A2DP SNK")) {
                devicePath = _wcsdup(pDetail->DevicePath);
                wprintf(L"找到设备: %ws\n  路径: %ws\n", friendlyName, devicePath);
                free(buf);
                break;
            }
        }
        free(buf);
    }
    SetupDiDestroyDeviceInfoList(hDevInfo);

    if (!devicePath) { printf("未找到 A2DP SNK 设备\n"); return 1; }

    // TryCreateFromId
    HSTRING hsId = MakeHString(devicePath);
    BOOLEAN created = FALSE;
    void* conn = NULL;
    HRESULT hr = statics->lpVtbl->TryCreateFromId(statics, hsId, &created, &conn);
    WindowsDeleteString(hsId);
    statics->lpVtbl->Release(statics);
    wprintf(L"TryCreateFromId: hr=0x%08X, created=%d\n", hr, created);

    if (!conn) { printf("创建连接对象失败\n"); return 1; }

    // 打印连接对象的接口 IID
    PrintIids(conn, L"连接对象");

    // 尝试调用方法 (先测试 get_DeviceId，索引6)
    // IUnknown(3) + IInspectable(3) = 6, 然后是属性和方法
    // 第 6 个方法应该是 get_DeviceId
    void** vtbl = *(void***)(conn);
    wprintf(L"\nvtable 方法数 (前20个):\n");
    for (int i = 0; i < 20; i++) {
        wprintf(L"  [%d] %p\n", i, vtbl[i]);
    }

    // 试试 get_DeviceId (索引 6)
    typedef HRESULT (STDMETHODCALLTYPE *get_DeviceId_t)(void*, HSTRING*);
    get_DeviceId_t getDevId = (get_DeviceId_t)vtbl[6];
    HSTRING devId = NULL;
    hr = getDevId(conn, &devId);
    wprintf(L"\nget_DeviceId: hr=0x%08X\n", hr);
    if (SUCCEEDED(hr)) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(devId, &len);
        wprintf(L"  DeviceId: %.*ls\n", len, str);
        WindowsDeleteString(devId);
    }

    // 试试 get_State (索引 7)
    typedef HRESULT (STDMETHODCALLTYPE *get_State_t)(void*, int*);
    get_State_t getState = (get_State_t)vtbl[7];
    int state = -1;
    hr = getState(conn, &state);
    wprintf(L"get_State: hr=0x%08X, state=%d\n", hr, state);

    // 试试 StartAsync (索引 10, 前面是 2 个属性 + 2 个事件方法 = 4，加上 IInspectable 的 6 个 = 10)
    // 不对，让我们数一下：
    // IUnknown: QueryInterface, AddRef, Release (3)
    // IInspectable: GetIids, GetRuntimeClassName, GetTrustLevel (3)
    // 合计: 6
    // 属性: get_DeviceId (1), get_State (2)
    // 事件: add_StateChanged (3), remove_StateChanged (4)
    // 方法: StartAsync (5), OpenAsync (6), Close (7)
    // 所以 StartAsync 索引 = 6 + 5 = 11?

    // 先不调用 StartAsync，容易崩溃。先打印 runtime class name
    typedef HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName_t)(void*, HSTRING*);
    GetRuntimeClassName_t getRCN = (GetRuntimeClassName_t)vtbl[4];
    HSTRING rcName = NULL;
    if (SUCCEEDED(getRCN(conn, &rcName))) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(rcName, &len);
        wprintf(L"RuntimeClassName: %.*ls\n", len, str);
        WindowsDeleteString(rcName);
    }

    // 释放
    typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
    Release_t release = (Release_t)vtbl[2];
    release(conn);
    free(devicePath);

    RoUninitialize();
    wprintf(L"\nDone\n");
    return 0;
}

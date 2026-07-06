// test7.c - 分步测试，先确认基本属性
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

typedef struct IAPCStaticsVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG (STDMETHODCALLTYPE *Release)(void* This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(void* This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void* This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void* This, TrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *GetDeviceSelector)(void* This, HSTRING* result);
    HRESULT (STDMETHODCALLTYPE *TryCreateFromId)(void* This, HSTRING deviceId, void** connection, BOOLEAN* retval);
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
    wprintf(L"Step 1: RoInitialize\n");
    RoInitialize(RO_INIT_MULTITHREADED);

    wprintf(L"Step 2: GetActivationFactory\n");
    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    HRESULT hr = RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);
    wprintf(L"  hr=0x%08X, statics=%p\n", hr, statics);
    if (!statics) { wprintf(L"Failed\n"); return 1; }

    wprintf(L"\nStep 3: 找到 A2DP SNK 设备\n");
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
            size_t pathLen = wcslen(pDetail->DevicePath);
            if (pathLen >= 4 && wcscmp(pDetail->DevicePath + pathLen - 4, L"\\snk") == 0) {
                devicePath = _wcsdup(pDetail->DevicePath);
                wprintf(L"  找到: %ws\n", devicePath);
                free(buf);
                break;
            }
        }
        free(buf);
    }
    SetupDiDestroyDeviceInfoList(hDevInfo);
    if (!devicePath) { wprintf(L"  未找到\n"); return 1; }

    wprintf(L"\nStep 4: TryCreateFromId\n");
    HSTRING hsId = MakeHString(devicePath);
    void* conn = NULL;
    BOOLEAN success = FALSE;
    hr = statics->lpVtbl->TryCreateFromId(statics, hsId, &conn, &success);
    WindowsDeleteString(hsId);
    wprintf(L"  hr=0x%08X, success=%d, conn=%p\n", hr, success, conn);
    statics->lpVtbl->Release(statics);
    if (!conn) { wprintf(L"  创建失败\n"); return 1; }

    wprintf(L"\nStep 5: PrintIids\n");
    PrintIids(conn, L"连接对象");

    wprintf(L"\nStep 6: vtable 指针 (前15个)\n");
    void** vtbl = *(void***)(conn);
    for (int i = 0; i < 15; i++) {
        wprintf(L"  [%2d] %p\n", i, vtbl[i]);
    }

    wprintf(L"\nStep 7: get_DeviceId (索引 6)\n");
    typedef HRESULT (STDMETHODCALLTYPE *get_DeviceId_t)(void*, HSTRING*);
    get_DeviceId_t getDevId = (get_DeviceId_t)vtbl[6];
    HSTRING devId = NULL;
    hr = getDevId(conn, &devId);
    wprintf(L"  hr=0x%08X\n", hr);
    if (SUCCEEDED(hr)) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(devId, &len);
        wprintf(L"  = %.*ls\n", len, str);
        WindowsDeleteString(devId);
    }

    wprintf(L"\nStep 8: get_State (索引 7)\n");
    typedef HRESULT (STDMETHODCALLTYPE *get_State_t)(void*, int*);
    get_State_t getState = (get_State_t)vtbl[7];
    int state = -1;
    hr = getState(conn, &state);
    wprintf(L"  hr=0x%08X, state=%d\n", hr, state);

    wprintf(L"\nStep 9: RuntimeClassName (索引 4)\n");
    typedef HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName_t)(void*, HSTRING*);
    GetRuntimeClassName_t getRCN = (GetRuntimeClassName_t)vtbl[4];
    HSTRING rcName = NULL;
    if (SUCCEEDED(getRCN(conn, &rcName))) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(rcName, &len);
        wprintf(L"  = %.*ls\n", len, str);
        WindowsDeleteString(rcName);
    }

    wprintf(L"\nStep 10: Release\n");
    typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
    Release_t releaseConn = (Release_t)vtbl[2];
    releaseConn(conn);
    free(devicePath);

    RoUninitialize();
    wprintf(L"\nDone\n");
    return 0;
}

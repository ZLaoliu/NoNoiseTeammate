// test12.c - 逐个测试索引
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
    HRESULT (STDMETHODCALLTYPE *TryCreateFromId)(void* This, HSTRING deviceId, void** connection);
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

int main() {
    wprintf(L"RoInitialize\n");
    RoInitialize(RO_INIT_MULTITHREADED);

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);
    if (!statics) { wprintf(L"Failed\n"); return 1; }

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
                free(buf);
                break;
            }
        }
        free(buf);
    }
    SetupDiDestroyDeviceInfoList(hDevInfo);
    if (!devicePath) { wprintf(L"未找到设备\n"); return 1; }

    HSTRING hsId = MakeHString(devicePath);
    void* conn = NULL;
    statics->lpVtbl->TryCreateFromId(statics, hsId, &conn);
    WindowsDeleteString(hsId);
    statics->lpVtbl->Release(statics);
    wprintf(L"conn=%p\n\n", conn);
    if (!conn) return 1;

    void** vtbl = *(void***)(conn);

    // 先只测试索引 6 和 7 (已知是属性)
    wprintf(L"测试索引 6 (get_DeviceId?): ");
    typedef HRESULT (STDMETHODCALLTYPE *fn6_t)(void*, HSTRING*);
    fn6_t fn6 = (fn6_t)vtbl[6];
    HSTRING hs6 = NULL;
    HRESULT hr = fn6(conn, &hs6);
    wprintf(L"hr=0x%08X", hr);
    if (SUCCEEDED(hr)) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(hs6, &len);
        wprintf(L", len=%d, '%.*ls'", len, len, str);
        WindowsDeleteString(hs6);
    }
    wprintf(L"\n");

    wprintf(L"测试索引 7 (get_State?): ");
    typedef HRESULT (STDMETHODCALLTYPE *fn7_t)(void*, int*);
    fn7_t fn7 = (fn7_t)vtbl[7];
    int val7 = -1;
    hr = fn7(conn, &val7);
    wprintf(L"hr=0x%08X, val=%d (0x%08X)\n", hr, val7, (unsigned)val7);

    // 索引 8, 9 是事件 add/remove，先不测试
    // 索引 10 是 StartAsync
    wprintf(L"测试索引 10 (StartAsync?): ");
    typedef HRESULT (STDMETHODCALLTYPE *fn10_t)(void*, void**);
    fn10_t fn10 = (fn10_t)vtbl[10];
    void* async10 = NULL;
    hr = fn10(conn, &async10);
    wprintf(L"hr=0x%08X, async=%p\n", hr, async10);
    if (async10) {
        // 检查一下这个异步对象的 vtable 大小是否合理
        void** av = *(void***)async10;
        // get_Status 应该在索引 7
        typedef HRESULT (STDMETHODCALLTYPE *gs_t)(void*, int*);
        gs_t gs = (gs_t)av[7];
        int st = -1;
        hr = gs(async10, &st);
        wprintf(L"  get_Status: hr=0x%08X, status=%d (0=Started,1=Completed,2=Error)\n", hr, st);

        // 先 Release 掉，后面我们再测试等待
        typedef ULONG (STDMETHODCALLTYPE *rel_t)(void*);
        rel_t rel = (rel_t)av[2];
        rel(async10);
    }

    // 索引 11 是 OpenAsync
    wprintf(L"测试索引 11 (OpenAsync?): ");
    typedef HRESULT (STDMETHODCALLTYPE *fn11_t)(void*, void**);
    fn11_t fn11 = (fn11_t)vtbl[11];
    void* async11 = NULL;
    hr = fn11(conn, &async11);
    wprintf(L"hr=0x%08X, async=%p\n", hr, async11);
    if (async11) {
        void** av = *(void***)async11;
        typedef HRESULT (STDMETHODCALLTYPE *gs_t)(void*, int*);
        gs_t gs = (gs_t)av[7];
        int st = -1;
        hr = gs(async11, &st);
        wprintf(L"  get_Status: hr=0x%08X, status=%d\n", hr, st);
        typedef ULONG (STDMETHODCALLTYPE *rel_t)(void*);
        rel_t rel = (rel_t)av[2];
        rel(async11);
    }

    // Release conn
    typedef ULONG (STDMETHODCALLTYPE *rel_t)(void*);
    rel_t rel = (rel_t)vtbl[2];
    rel(conn);
    free(devicePath);

    RoUninitialize();
    wprintf(L"\nDone\n");
    return 0;
}

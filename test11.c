// test11.c - 验证 AudioPlaybackConnection 方法索引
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

// 测试索引 idx 是不是返回 int 的 getter
static int TestIntGetter(void* obj, int idx, const wchar_t* name) {
    void** vtbl = *(void***)(obj);
    typedef HRESULT (STDMETHODCALLTYPE *fn_t)(void*, int*);
    fn_t fn = (fn_t)vtbl[idx];
    int val = 0xDEAD;
    HRESULT hr = fn(obj, &val);
    wprintf(L"  [%d] %ls: hr=0x%08X, val=%d (0x%08X)\n", idx, name, hr, val, (unsigned)val);
    return SUCCEEDED(hr) ? 1 : 0;
}

// 测试索引 idx 是不是返回 HSTRING 的 getter
static int TestHStringGetter(void* obj, int idx, const wchar_t* name) {
    void** vtbl = *(void***)(obj);
    typedef HRESULT (STDMETHODCALLTYPE *fn_t)(void*, HSTRING*);
    fn_t fn = (fn_t)vtbl[idx];
    HSTRING hs = NULL;
    HRESULT hr = fn(obj, &hs);
    if (SUCCEEDED(hr)) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(hs, &len);
        wprintf(L"  [%d] %ls: hr=0x%08X, len=%d, '%.*ls'\n", idx, name, hr, len, len, str);
        WindowsDeleteString(hs);
        return 1;
    }
    wprintf(L"  [%d] %ls: hr=0x%08X (失败)\n", idx, name, hr);
    return 0;
}

// 测试索引 idx 是不是返回 IAsyncAction 的方法
static int TestAsyncAction(void* obj, int idx, const wchar_t* name) {
    void** vtbl = *(void***)(obj);
    typedef HRESULT (STDMETHODCALLTYPE *fn_t)(void*, void**);
    fn_t fn = (fn_t)vtbl[idx];
    void* async = NULL;
    HRESULT hr = fn(obj, &async);
    wprintf(L"  [%d] %ls: hr=0x%08X, async=%p\n", idx, name, hr, async);
    if (async) {
        // 验证是不是有 get_Status (索引 7)
        void** aVtbl = *(void***)(async);
        typedef HRESULT (STDMETHODCALLTYPE *getSt_t)(void*, int*);
        getSt_t getSt = (getSt_t)aVtbl[7];
        int st = -1;
        hr = getSt(async, &st);
        wprintf(L"       -> get_Status: hr=0x%08X, status=%d\n", hr, st);
        // Release
        typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
        Release_t rel = (Release_t)aVtbl[2];
        rel(async);
        return 1;
    }
    return 0;
}

int main() {
    RoInitialize(RO_INIT_MULTITHREADED);

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);
    if (!statics) { wprintf(L"Failed to get statics\n"); return 1; }

    // 找 A2DP SNK 设备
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
                wprintf(L"设备: %ws\n", devicePath);
                free(buf);
                break;
            }
        }
        free(buf);
    }
    SetupDiDestroyDeviceInfoList(hDevInfo);
    if (!devicePath) { wprintf(L"未找到设备\n"); return 1; }

    // TryCreateFromId
    HSTRING hsId = MakeHString(devicePath);
    void* conn = NULL;
    statics->lpVtbl->TryCreateFromId(statics, hsId, &conn);
    WindowsDeleteString(hsId);
    statics->lpVtbl->Release(statics);
    wprintf(L"conn=%p\n\n", conn);
    if (!conn) return 1;

    wprintf(L"=== 测试属性 getters (索引 6-9) ===\n");
    // 先测试 HSTRING getters
    TestHStringGetter(conn, 6, L"HSTRING?");
    TestHStringGetter(conn, 7, L"HSTRING?");
    TestHStringGetter(conn, 8, L"HSTRING?");
    TestHStringGetter(conn, 9, L"HSTRING?");

    wprintf(L"\n=== 测试 int getters (索引 6-9) ===\n");
    TestIntGetter(conn, 6, L"int?");
    TestIntGetter(conn, 7, L"int?");
    TestIntGetter(conn, 8, L"int?");
    TestIntGetter(conn, 9, L"int?");

    wprintf(L"\n=== 测试异步方法 (索引 10-13) ===\n");
    TestAsyncAction(conn, 10, L"Async?");
    TestAsyncAction(conn, 11, L"Async?");
    TestAsyncAction(conn, 12, L"Async?");
    TestAsyncAction(conn, 13, L"Async?");

    // Release
    typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
    Release_t rel = *(Release_t*)(*(void**)conn + 2 * sizeof(void*));
    rel(conn);
    free(devicePath);

    RoUninitialize();
    wprintf(L"\nDone\n");
    return 0;
}

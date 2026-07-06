// test13.c - 测试 StartAsync 完成情况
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
                wprintf(L"设备: %ws\n", devicePath);
                free(buf);
                break;
            }
        }
        free(buf);
    }
    SetupDiDestroyDeviceInfoList(hDevInfo);
    if (!devicePath) { wprintf(L"未找到\n"); return 1; }

    HSTRING hsId = MakeHString(devicePath);
    void* conn = NULL;
    statics->lpVtbl->TryCreateFromId(statics, hsId, &conn);
    WindowsDeleteString(hsId);
    statics->lpVtbl->Release(statics);
    if (!conn) { wprintf(L"创建失败\n"); return 1; }

    void** vtbl = *(void***)(conn);

    // StartAsync (索引 10)
    wprintf(L"\n调用 StartAsync...\n");
    typedef HRESULT (STDMETHODCALLTYPE *fn_t)(void*, void**);
    fn_t startFn = (fn_t)vtbl[10];
    void* startOp = NULL;
    HRESULT hr = startFn(conn, &startOp);
    wprintf(L"  hr=0x%08X, op=%p\n", hr, startOp);

    if (startOp) {
        void** av = *(void***)startOp;
        typedef HRESULT (STDMETHODCALLTYPE *gs_t)(void*, int*);
        gs_t getStatus = (gs_t)av[7];
        typedef HRESULT (STDMETHODCALLTYPE *ge_t)(void*, HRESULT*);
        ge_t getErr = (ge_t)av[8];
        typedef ULONG (STDMETHODCALLTYPE *rel_t)(void*);
        rel_t rel = (rel_t)av[2];

        // 轮询状态 5 秒
        int status = -1;
        for (int i = 0; i < 50; i++) {
            getStatus(startOp, &status);
            if (i % 10 == 0) wprintf(L"  等待 %d/50, status=%d\n", i, status);
            if (status != 0) break;
            Sleep(100);
        }
        wprintf(L"  最终 status=%d (0=Started, 1=Completed, 2=Error, 3=Canceled)\n", status);

        if (status == 2) { // Error
            HRESULT err = 0;
            getErr(startOp, &err);
            wprintf(L"  ErrorCode: 0x%08X\n", err);
        }

        // 调用 GetResults (IAsyncAction 的 GetResults 无返回值，在索引 10)
        if (status == 1) {
            wprintf(L"  调用 GetResults...\n");
            typedef HRESULT (STDMETHODCALLTYPE *gr_t)(void*);
            gr_t getResults = (gr_t)av[10];
            hr = getResults(startOp);
            wprintf(L"  GetResults: hr=0x%08X\n", hr);
        }

        rel(startOp);
    }

    // 再测一下 get_State (索引 7) 看看值
    wprintf(L"\nStart 后 get_State (索引 7): ");
    typedef HRESULT (STDMETHODCALLTYPE *gs2_t)(void*, int*);
    gs2_t gs2 = (gs2_t)vtbl[7];
    int state = -1;
    hr = gs2(conn, &state);
    wprintf(L"hr=0x%08X, val=%d (0x%08X)\n", hr, state, (unsigned)state);

    // Close (索引 12)
    wprintf(L"\n调用 Close (索引 12)...\n");
    typedef void (STDMETHODCALLTYPE *close_t)(void*);
    close_t closeFn = (close_t)vtbl[12];
    closeFn(conn);
    wprintf(L"  Close 完成\n");

    // Release
    typedef ULONG (STDMETHODCALLTYPE *rel_t)(void*);
    rel_t rel = (rel_t)vtbl[2];
    rel(conn);
    free(devicePath);

    RoUninitialize();
    wprintf(L"\nDone\n");
    return 0;
}

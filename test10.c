// test10.c - 验证单参数 retval，并测试实例方法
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

// IAudioPlaybackConnectionStatics - 只有一个 out 参数 (retval = connection)
typedef struct IAPCStaticsVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG (STDMETHODCALLTYPE *Release)(void* This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(void* This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void* This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void* This, TrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *GetDeviceSelector)(void* This, HSTRING* result);
    HRESULT (STDMETHODCALLTYPE *TryCreateFromId)(void* This, HSTRING deviceId, void** connection /* retval */);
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
    wprintf(L"Step 1: RoInitialize\n");
    RoInitialize(RO_INIT_MULTITHREADED);

    wprintf(L"Step 2: GetActivationFactory\n");
    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    HRESULT hr = RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);
    wprintf(L"  hr=0x%08X, statics=%p\n", hr, statics);
    if (!statics) return 1;

    wprintf(L"\nStep 3: 找 A2DP SNK 设备\n");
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

    wprintf(L"\nStep 4: TryCreateFromId (单 out 参数)\n");
    HSTRING hsId = MakeHString(devicePath);
    void* conn = NULL;
    hr = statics->lpVtbl->TryCreateFromId(statics, hsId, &conn);
    WindowsDeleteString(hsId);
    statics->lpVtbl->Release(statics);
    wprintf(L"  hr=0x%08X, conn=%p\n", hr, conn);
    if (!conn) { wprintf(L"  创建失败\n"); return 1; }

    wprintf(L"\nStep 5: RuntimeClassName 验证\n");
    typedef HRESULT (STDMETHODCALLTYPE *GetRCN_t)(void*, HSTRING*);
    GetRCN_t getRCN = *(GetRCN_t*)(*(void**)conn + 4 * sizeof(void*));
    HSTRING rcn = NULL;
    if (SUCCEEDED(getRCN(conn, &rcn))) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(rcn, &len);
        wprintf(L"  = %.*ls\n", len, str);
        WindowsDeleteString(rcn);
    }

    wprintf(L"\nStep 6: GetIids\n");
    typedef HRESULT (STDMETHODCALLTYPE *GetIids_t)(void*, ULONG*, IID**);
    GetIids_t getIids = *(GetIids_t*)(*(void**)conn + 3 * sizeof(void*));
    ULONG iidCount = 0;
    IID* iids = NULL;
    if (SUCCEEDED(getIids(conn, &iidCount, &iids))) {
        wprintf(L"  接口数: %d\n", iidCount);
        for (ULONG i = 0; i < iidCount; i++) {
            wprintf(L"  IID[%d]: %08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X\n",
                i, iids[i].Data1, iids[i].Data2, iids[i].Data3,
                iids[i].Data4[0], iids[i].Data4[1], iids[i].Data4[2], iids[i].Data4[3],
                iids[i].Data4[4], iids[i].Data4[5], iids[i].Data4[6], iids[i].Data4[7]);
        }
        CoTaskMemFree(iids);
    }

    wprintf(L"\nStep 7: vtable (前20个指针)\n");
    void** vtbl = *(void***)(conn);
    for (int i = 0; i < 20; i++) {
        wprintf(L"  [%2d] %p\n", i, vtbl[i]);
    }

    // 现在逐个测试索引 6+ 的方法，看看哪些是有效的
    // 先测试返回 HSTRING 的 (get_DeviceId)
    wprintf(L"\nStep 8: 测试属性 getters\n");

    // 测试索引 6 (可能是 get_DeviceId)
    typedef HRESULT (STDMETHODCALLTYPE *get_HSTRING_t)(void*, HSTRING*);
    wprintf(L"  测试索引 6 (get_DeviceId?): ");
    get_HSTRING_t fn6 = (get_HSTRING_t)vtbl[6];
    HSTRING hs6 = NULL;
    hr = fn6(conn, &hs6);
    if (SUCCEEDED(hr)) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(hs6, &len);
        wprintf(L"hr=0x%08X, len=%d, '%.*ls'\n", hr, len, len, str);
        WindowsDeleteString(hs6);
    } else {
        wprintf(L"hr=0x%08X\n", hr);
    }

    // 测试索引 7 (可能是 get_State)
    wprintf(L"  测试索引 7 (get_State?): ");
    typedef HRESULT (STDMETHODCALLTYPE *get_INT_t)(void*, int*);
    get_INT_t fn7 = (get_INT_t)vtbl[7];
    int val7 = -1;
    hr = fn7(conn, &val7);
    wprintf(L"hr=0x%08X, val=%d (0x%08X)\n", hr, val7, (unsigned)val7);

    // 测试索引 8 - 可能是 add_StateChanged
    // 先不测试事件，容易出问题

    // 直接测试 StartAsync (返回 IAsyncAction)
    // 根据文档顺序: DeviceId, State, add_StateChanged, remove_StateChanged, StartAsync, OpenAsync, Close
    // 索引: 6=get_DeviceId, 7=get_State, 8=add_StateChanged, 9=remove_StateChanged
    // 10=StartAsync, 11=OpenAsync, 12=Close
    wprintf(L"\nStep 10: 测试索引 10 (StartAsync?)\n");
    typedef HRESULT (STDMETHODCALLTYPE *StartAsync_t)(void*, void**);
    StartAsync_t startFn = (StartAsync_t)vtbl[10];
    void* startOp = NULL;
    hr = startFn(conn, &startOp);
    wprintf(L"  hr=0x%08X, op=%p\n", hr, startOp);

    if (startOp) {
        // 验证一下是不是 IAsyncAction (有 get_Status)
        typedef HRESULT (STDMETHODCALLTYPE *get_Status_t)(void*, int*);
        get_Status_t getStatus = *(get_Status_t*)(*(void**)startOp + 7 * sizeof(void*));
        int status = -1;
        hr = getStatus(startOp, &status);
        wprintf(L"  get_Status: hr=0x%08X, status=%d\n", hr, status);

        // 等待完成 (15秒)
        wprintf(L"  等待 Start 完成 (15秒)...\n");
        for (int i = 0; i < 150; i++) {
            getStatus(startOp, &status);
            if (status != 0) break;
            Sleep(100);
            if (i % 10 == 0) wprintf(L"    等待中... %ds\n", i/10);
        }
        wprintf(L"  最终 status=%d (1=Completed, 2=Error, 3=Canceled)\n", status);

        // 如果出错，获取 ErrorCode
        if (status == 2) {
            typedef HRESULT (STDMETHODCALLTYPE *get_ErrorCode_t)(void*, HRESULT*);
            get_ErrorCode_t getErr = *(get_ErrorCode_t*)(*(void**)startOp + 8 * sizeof(void*));
            HRESULT errCode = 0;
            getErr(startOp, &errCode);
            wprintf(L"  ErrorCode: 0x%08X\n", errCode);
        }

        // Release
        typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
        Release_t rel = *(Release_t*)(*(void**)startOp + 2 * sizeof(void*));
        rel(startOp);
    }

    // 再测一次 State
    wprintf(L"\nStep 11: Start 后再测几个索引的 int getter\n");
    typedef HRESULT (STDMETHODCALLTYPE *get_INT_t)(void*, int*);
    for (int idx = 6; idx < 12; idx++) {
        get_INT_t fn = (get_INT_t)vtbl[idx];
        int val = -1;
        hr = fn(conn, &val);
        wprintf(L"  索引 %d: hr=0x%08X, val=%d (0x%08X)\n", idx, hr, val, (unsigned)val);
    }

    // 测试 OpenAsync (索引 11)
    wprintf(L"\nStep 12: 测试索引 11 (OpenAsync?)\n");
    typedef HRESULT (STDMETHODCALLTYPE *OpenAsync_t)(void*, void**);
    OpenAsync_t openFn = (OpenAsync_t)vtbl[11];
    void* openOp = NULL;
    hr = openFn(conn, &openOp);
    wprintf(L"  hr=0x%08X, op=%p\n", hr, openOp);

    if (openOp) {
        typedef HRESULT (STDMETHODCALLTYPE *get_Status_t)(void*, int*);
        get_Status_t getStatus = *(get_Status_t*)(*(void**)openOp + 7 * sizeof(void*));
        typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
        Release_t rel = *(Release_t*)(*(void**)openOp + 2 * sizeof(void*));

        int status = -1;
        wprintf(L"  等待 Open 完成 (15秒)...\n");
        for (int i = 0; i < 150; i++) {
            getStatus(openOp, &status);
            if (status != 0) break;
            Sleep(100);
            if (i % 10 == 0) wprintf(L"    等待中... %ds\n", i/10);
        }
        wprintf(L"  最终 status=%d\n", status);

        if (status == 1) { // Completed
            // GetResults
            typedef HRESULT (STDMETHODCALLTYPE *GetResults_t)(void*, void**);
            GetResults_t getResults = *(GetResults_t*)(*(void**)openOp + 10 * sizeof(void*));
            void* result = NULL;
            hr = getResults(openOp, &result);
            wprintf(L"  GetResults: hr=0x%08X, result=%p\n", hr, result);
            if (result) {
                void** resVtbl = *(void***)(result);
                // 测试属性 (索引 6, 7)
                typedef HRESULT (STDMETHODCALLTYPE *get_INT_t2)(void*, int*);
                int s = -1;
                get_INT_t2 fn = (get_INT_t2)resVtbl[6];
                fn(result, &s);
                wprintf(L"  result[6] (Status?): %d\n", s);

                typedef HRESULT (STDMETHODCALLTYPE *get_HR_t)(void*, HRESULT*);
                get_HR_t fn2 = (get_HR_t)resVtbl[7];
                HRESULT extErr = 0;
                fn2(result, &extErr);
                wprintf(L"  result[7] (ExtendedError?): 0x%08X\n", extErr);

                rel(result);
            }
        } else if (status == 2) {
            typedef HRESULT (STDMETHODCALLTYPE *get_ErrorCode_t)(void*, HRESULT*);
            get_ErrorCode_t getErr = *(get_ErrorCode_t*)(*(void**)openOp + 8 * sizeof(void*));
            HRESULT errCode = 0;
            getErr(openOp, &errCode);
            wprintf(L"  ErrorCode: 0x%08X\n", errCode);
        }
        rel(openOp);
    }

    // 释放
    typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
    Release_t releaseConn = (Release_t)vtbl[2];
    releaseConn(conn);
    free(devicePath);

    RoUninitialize();
    wprintf(L"\nDone\n");
    return 0;
}

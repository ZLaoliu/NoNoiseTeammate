// test6.c - 修正 TryCreateFromId 参数顺序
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

// 修正后的 IAudioPlaybackConnectionStatics vtbl
// C#: static bool TryCreateFromId(string deviceId, out AudioPlaybackConnection result);
// COM: HRESULT TryCreateFromId(This, HSTRING deviceId, void** result, boolean* retval);
typedef struct IAPCStaticsVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG (STDMETHODCALLTYPE *Release)(void* This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(void* This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void* This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void* This, TrustLevel *trustLevel);
    HRESULT (STDMETHODCALLTYPE *GetDeviceSelector)(void* This, HSTRING* result);
    // TryCreateFromId: retval 是最后一个参数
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
    RoInitialize(RO_INIT_MULTITHREADED);

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);

    if (!statics) { printf("Failed to get statics\n"); return 1; }

    // 找到 A2DP SNK 设备路径 (结尾带 \snk 的)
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
            // 路径以 \snk 结尾的才是 A2DP Sink 接口
            size_t pathLen = wcslen(pDetail->DevicePath);
            if (pathLen >= 4 && wcscmp(pDetail->DevicePath + pathLen - 4, L"\\snk") == 0) {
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

    // TryCreateFromId (修正参数顺序)
    HSTRING hsId = MakeHString(devicePath);
    void* conn = NULL;
    BOOLEAN success = FALSE;
    HRESULT hr = statics->lpVtbl->TryCreateFromId(statics, hsId, &conn, &success);
    WindowsDeleteString(hsId);
    statics->lpVtbl->Release(statics);
    wprintf(L"TryCreateFromId: hr=0x%08X, success=%d, conn=%p\n", hr, success, conn);

    if (!conn) { printf("创建连接对象失败\n"); return 1; }

    // 打印连接对象的接口 IID
    PrintIids(conn, L"连接对象");

    // 打印 vtable 前 30 个方法指针
    void** vtbl = *(void***)(conn);
    wprintf(L"\nvtable (前30个):\n");
    for (int i = 0; i < 30; i++) {
        wprintf(L"  [%2d] %p\n", i, vtbl[i]);
    }

    // 测试 get_DeviceId (索引 6)
    typedef HRESULT (STDMETHODCALLTYPE *get_DeviceId_t)(void*, HSTRING*);
    get_DeviceId_t getDevId = (get_DeviceId_t)vtbl[6];
    HSTRING devId = NULL;
    hr = getDevId(conn, &devId);
    wprintf(L"\nget_DeviceId: hr=0x%08X\n", hr);
    if (SUCCEEDED(hr)) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(devId, &len);
        wprintf(L"  = %.*ls\n", len, str);
        WindowsDeleteString(devId);
    }

    // 测试 get_State (索引 7)
    typedef HRESULT (STDMETHODCALLTYPE *get_State_t)(void*, int*);
    get_State_t getState = (get_State_t)vtbl[7];
    int state = -1;
    hr = getState(conn, &state);
    wprintf(L"get_State: hr=0x%08X, state=%d\n", hr, state);

    // 测试 RuntimeClassName (索引 4)
    typedef HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName_t)(void*, HSTRING*);
    GetRuntimeClassName_t getRCN = (GetRuntimeClassName_t)vtbl[4];
    HSTRING rcName = NULL;
    if (SUCCEEDED(getRCN(conn, &rcName))) {
        UINT32 len = 0;
        PCWSTR str = WindowsGetStringRawBuffer(rcName, &len);
        wprintf(L"RuntimeClassName: %.*ls\n", len, str);
        WindowsDeleteString(rcName);
    }

    // 现在，让我们确认 AudioPlaybackConnection 实例接口的方法顺序
    // 文档: https://learn.microsoft.com/en-us/uwp/api/windows.media.audio.audioplaybackconnection
    // 属性:
    //   DeviceId (string) - 只读 - getter at 6
    //   State (AudioPlaybackConnectionState) - 只读 - getter at 7
    // 事件:
    //   StateChanged - add at 8, remove at 9
    // 方法:
    //   StartAsync() - IAsyncAction - at 10
    //   OpenAsync() - IAsyncOperation<AudioPlaybackConnectionOpenResult> - at 11
    //   Close() - at 12

    // 尝试 StartAsync (索引 10)
    wprintf(L"\n尝试 StartAsync...\n");
    typedef HRESULT (STDMETHODCALLTYPE *StartAsync_t)(void*, void**);
    StartAsync_t startAsync = (StartAsync_t)vtbl[10];
    void* startOp = NULL;
    hr = startAsync(conn, &startOp);
    wprintf(L"StartAsync: hr=0x%08X, op=%p\n", hr, startOp);

    if (startOp) {
        // 等待 Start 完成
        wprintf(L"等待 Start 完成...\n");
        // IAsyncInfo::get_Status 在索引 7 (IUnknown 3 + IInspectable 3 + get_Id 1 = 7)
        typedef HRESULT (STDMETHODCALLTYPE *get_Status_t)(void*, int*);
        get_Status_t getStatus = *(get_Status_t*)(*(void**)startOp + 7 * sizeof(void*));
        typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
        Release_t release = *(Release_t*)(*(void**)startOp + 2 * sizeof(void*));

        int status = 0;
        for (int i = 0; i < 100; i++) { // 最多等 10 秒
            getStatus(startOp, &status);
            if (status != 0) break; // 0 = Started
            Sleep(100);
        }
        wprintf(L"Start 最终状态: %d (1=Completed, 2=Error, 3=Canceled)\n", status);
        release(startOp);
    }

    // 再检查 State
    state = -1;
    getState(conn, &state);
    wprintf(L"Start 后 State: %d (0=Disconnected, 1=Connected?)\n", state);

    // 尝试 OpenAsync (索引 11)
    wprintf(L"\n尝试 OpenAsync...\n");
    typedef HRESULT (STDMETHODCALLTYPE *OpenAsync_t)(void*, void**);
    OpenAsync_t openAsync = (OpenAsync_t)vtbl[11];
    void* openOp = NULL;
    hr = openAsync(conn, &openOp);
    wprintf(L"OpenAsync: hr=0x%08X, op=%p\n", hr, openOp);

    if (openOp) {
        wprintf(L"等待 Open 完成 (最多30秒)...\n");
        typedef HRESULT (STDMETHODCALLTYPE *get_Status_t)(void*, int*);
        get_Status_t getStatus = *(get_Status_t*)(*(void**)openOp + 7 * sizeof(void*));
        typedef HRESULT (STDMETHODCALLTYPE *GetResults_t)(void*, void**);
        // IAsyncOperation 的 GetResults 在索引 10 (IUnknown 3 + IInspectable 3 + IAsyncInfo 4 = 10)
        GetResults_t getResults = *(GetResults_t*)(*(void**)openOp + 10 * sizeof(void*));
        typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
        Release_t release = *(Release_t*)(*(void**)openOp + 2 * sizeof(void*));

        int status = 0;
        for (int i = 0; i < 300; i++) { // 最多等 30 秒
            getStatus(openOp, &status);
            if (status != 0) break;
            Sleep(100);
        }
        wprintf(L"Open 最终状态: %d (1=Completed)\n", status);

        if (status == 1) { // Completed
            void* result = NULL;
            hr = getResults(openOp, &result);
            wprintf(L"GetResults: hr=0x%08X, result=%p\n", hr, result);
            if (result) {
                // AudioPlaybackConnectionOpenResult
                // 属性: Status, ExtendedError
                void** resVtbl = *(void***)(result);
                // get_Status 在索引 6
                typedef HRESULT (STDMETHODCALLTYPE *get_Status_t2)(void*, int*);
                get_Status_t2 getResStatus = (get_Status_t2)resVtbl[6];
                int resStatus = -1;
                getResStatus(result, &resStatus);
                // get_ExtendedError 在索引 7
                typedef HRESULT (STDMETHODCALLTYPE *get_ExtendedError_t)(void*, HRESULT*);
                get_ExtendedError_t getExtErr = (get_ExtendedError_t)resVtbl[7];
                HRESULT extErr = 0;
                getExtErr(result, &extErr);
                wprintf(L"结果 Status: %d (0=Success, 1=TimedOut, 2=DeniedBySystem, 3=UnknownFailure)\n", resStatus);
                wprintf(L"结果 ExtendedError: 0x%08X\n", extErr);
                release(result);
            }
        }
        release(openOp);
    }

    // 最终状态
    state = -1;
    getState(conn, &state);
    wprintf(L"\n最终 State: %d\n", state);

    // Close + Release
    typedef void (STDMETHODCALLTYPE *Close_t)(void*);
    Close_t close = (Close_t)vtbl[12];
    wprintf(L"调用 Close...\n");
    close(conn);

    typedef ULONG (STDMETHODCALLTYPE *Release_t2)(void*);
    Release_t2 releaseConn = (Release_t2)vtbl[2];
    releaseConn(conn);
    free(devicePath);

    RoUninitialize();
    wprintf(L"\nDone\n");
    return 0;
}

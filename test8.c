// test8.c - 测试 TryCreateFromId 参数顺序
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
    // 我们把两个 out 参数都定义成 void*，看看哪个对应哪个
    HRESULT (STDMETHODCALLTYPE *TryCreateFromId)(void* This, HSTRING deviceId, void* out1, void* out2);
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

// 验证一个对象是不是有效的 WinRT 对象（通过 QueryInterface IInspectable）
static BOOL IsValidWinRtObject(void* obj) {
    if (!obj) return FALSE;
    typedef HRESULT (STDMETHODCALLTYPE *QI_t)(void*, REFIID, void**);
    QI_t qi = *(QI_t*)(*(void**)obj);
    IID iidInspectable = { 0xAF86E2E0, 0xB12D, 0x4C6A,
        { 0x9C, 0x5A, 0xD7, 0xAA, 0x65, 0x10, 0x1E, 0x90 } };
    void* inspectable = NULL;
    if (SUCCEEDED(qi(obj, &iidInspectable, &inspectable)) && inspectable) {
        // Release
        typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
        Release_t rel = *(Release_t*)(*(void**)inspectable + 2 * sizeof(void*));
        rel(inspectable);
        return TRUE;
    }
    return FALSE;
}

int main() {
    RoInitialize(RO_INIT_MULTITHREADED);

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);
    if (!statics) { printf("Failed to get statics\n"); return 1; }

    // 找到 A2DP SNK 设备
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
                wprintf(L"设备路径: %ws\n", devicePath);
                free(buf);
                break;
            }
        }
        free(buf);
    }
    SetupDiDestroyDeviceInfoList(hDevInfo);
    if (!devicePath) { wprintf(L"未找到设备\n"); return 1; }

    // 初始化两个变量为已知值
    void* outA = (void*)0xAAAAAAAA;
    void* outB = (void*)0xBBBBBBBB;

    HSTRING hsId = MakeHString(devicePath);
    HRESULT hr = statics->lpVtbl->TryCreateFromId(statics, hsId, &outA, &outB);
    WindowsDeleteString(hsId);

    wprintf(L"TryCreateFromId: hr=0x%08X\n", hr);
    wprintf(L"  outA = %p (bool 解释: %s)\n", outA, outA ? "TRUE" : "FALSE");
    wprintf(L"  outB = %p (bool 解释: %s)\n", outB, outB ? "TRUE" : "FALSE");
    wprintf(L"  outA 是有效 WinRT 对象: %d\n", IsValidWinRtObject(outA));
    wprintf(L"  outB 是有效 WinRT 对象: %d\n", IsValidWinRtObject(outB));

    // 确定哪个是 connection 对象，哪个是 bool 返回值
    void* conn = NULL;
    BOOL success = FALSE;
    if (IsValidWinRtObject(outA)) {
        conn = outA;
        success = (BOOL)(intptr_t)outB;
        wprintf(L"\n结论: outA=connection, outB=bool(retval)\n");
        wprintf(L"  顺序: TryCreateFromId(This, deviceId, &connection, &retval)\n");
    } else if (IsValidWinRtObject(outB)) {
        conn = outB;
        success = (BOOL)(intptr_t)outA;
        wprintf(L"\n结论: outA=bool(retval), outB=connection\n");
        wprintf(L"  顺序: TryCreateFromId(This, deviceId, &retval, &connection)\n");
    } else {
        wprintf(L"\n两个都不是有效对象？可能创建失败了。\n");
    }

    if (conn) {
        wprintf(L"\n连接对象 RuntimeClassName: ");
        typedef HRESULT (STDMETHODCALLTYPE *GetRCN_t)(void*, HSTRING*);
        GetRCN_t getRCN = *(GetRCN_t*)(*(void**)conn + 4 * sizeof(void*));
        HSTRING rcn = NULL;
        if (SUCCEEDED(getRCN(conn, &rcn))) {
            UINT32 len = 0;
            PCWSTR str = WindowsGetStringRawBuffer(rcn, &len);
            wprintf(L"%.*ls\n", len, str);
            WindowsDeleteString(rcn);
        }

        // 释放
        typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
        Release_t rel = *(Release_t*)(*(void**)conn + 2 * sizeof(void*));
        rel(conn);
    }

    statics->lpVtbl->Release(statics);
    free(devicePath);
    RoUninitialize();
    wprintf(L"\nDone\n");
    return 0;
}

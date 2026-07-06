// test9.c - 简化版，只用初始值判断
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

int main() {
    wprintf(L"RoInitialize\n");
    RoInitialize(RO_INIT_MULTITHREADED);

    wprintf(L"GetActivationFactory\n");
    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    HRESULT hr = RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);
    wprintf(L"  hr=0x%08X, statics=%p\n", hr, statics);
    if (!statics) return 1;

    wprintf(L"\n找 A2DP SNK 设备\n");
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

    // 初始化两个变量为已知值
    UINT64 out1 = 0xDEADBEEFDEADBEEF;
    UINT64 out2 = 0xCAFEBABECAFEBABE;

    wprintf(L"\nTryCreateFromId...\n");
    HSTRING hsId = MakeHString(devicePath);
    hr = statics->lpVtbl->TryCreateFromId(statics, hsId, &out1, &out2);
    WindowsDeleteString(hsId);

    wprintf(L"  hr=0x%08X\n", hr);
    wprintf(L"  out1 = 0x%016llX\n", out1);
    wprintf(L"  out2 = 0x%016llX\n", out2);

    // 解释：
    // 如果 out1 看起来像指针（高地址，且非 0/1），out2 像 bool (0或1)
    // 那就是 out1=connection, out2=retval
    // 反之亦然

    BOOL out1_looks_like_ptr = (out1 > 0x10000 && out1 < 0x0000800000000000);
    BOOL out2_looks_like_ptr = (out2 > 0x10000 && out2 < 0x0000800000000000);
    BOOL out1_looks_like_bool = (out1 == 0 || out1 == 1);
    BOOL out2_looks_like_bool = (out2 == 0 || out2 == 1);

    wprintf(L"\n分析:\n");
    wprintf(L"  out1 像指针: %d, 像bool: %d\n", out1_looks_like_ptr, out1_looks_like_bool);
    wprintf(L"  out2 像指针: %d, 像bool: %d\n", out2_looks_like_ptr, out2_looks_like_bool);

    statics->lpVtbl->Release(statics);
    free(devicePath);
    RoUninitialize();
    wprintf(L"\nDone\n");
    return 0;
}

// test4.c - 获取设备接口路径并测试 TryCreateFromId
#include <windows.h>
#include <roapi.h>
#include <inspectable.h>
#include <winstring.h>
#include <setupapi.h>
#include <initguid.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <bthdef.h>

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

// 尝试对一个设备接口类下的所有接口路径测试 TryCreateFromId
static void TestInterfaceClass(IAPCStatics* statics, const GUID* interfaceGuid, const wchar_t* name) {
    HDEVINFO hDevInfo = SetupDiGetClassDevsW(interfaceGuid, NULL, NULL,
        DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (hDevInfo == INVALID_HANDLE_VALUE) return;

    SP_DEVICE_INTERFACE_DATA ifData;
    ifData.cbSize = sizeof(ifData);

    wprintf(L"\n=== %s ===\n", name);
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(hDevInfo, NULL, interfaceGuid, i, &ifData); i++) {
        DWORD requiredSize = 0;
        SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, NULL, 0, &requiredSize, NULL);
        if (requiredSize == 0) continue;

        BYTE* buf = (BYTE*)malloc(requiredSize);
        SP_DEVICE_INTERFACE_DETAIL_DATA_W* pDetail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W*)buf;
        pDetail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA devInfo;
        devInfo.cbSize = sizeof(devInfo);

        if (SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, pDetail, requiredSize, &requiredSize, &devInfo)) {
            WCHAR friendlyName[256] = {0};
            DWORD regType = 0, bytes = 0;
            SetupDiGetDeviceRegistryPropertyW(hDevInfo, &devInfo, SPDRP_FRIENDLYNAME,
                &regType, (PBYTE)friendlyName, sizeof(friendlyName), &bytes);

            wprintf(L"  [%d] %ws\n", i, friendlyName[0] ? friendlyName : L"(no name)");
            wprintf(L"      Path: %ws\n", pDetail->DevicePath);

            // 测试 TryCreateFromId
            HSTRING hsId = MakeHString(pDetail->DevicePath);
            BOOLEAN created = FALSE;
            void* conn = NULL;
            HRESULT hr = statics->lpVtbl->TryCreateFromId(statics, hsId, &created, &conn);
            wprintf(L"      TryCreateFromId: hr=0x%08X, created=%d\n", hr, created);
            WindowsDeleteString(hsId);

            if (conn) {
                wprintf(L"      >>> SUCCESS! <<<\n");
                // 释放
                typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
                Release_t release = *(Release_t*)(*(void**)conn + 2 * sizeof(void*));
                release(conn);
            }
        }
        free(buf);
    }
    SetupDiDestroyDeviceInfoList(hDevInfo);
}

// KSCATEGORY_AUDIO
DEFINE_GUID(KSCATEGORY_AUDIO,
    0x6994AD04, 0x93EF, 0x11D0, 0xA3, 0xCC, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96);

// 蓝牙设备接口
DEFINE_GUID(GUID_DEVINTERFACE_BLUETOOTH,
    0x0850302A, 0xB344, 0x4FDA, 0x9B, 0xE9, 0x60, 0x3F, 0xB6, 0x68, 0x21, 0x03);

int main() {
    RoInitialize(RO_INIT_MULTITHREADED);

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);

    if (!statics) { printf("Failed to get statics\n"); return 1; }

    // 测试各种设备接口类
    TestInterfaceClass(statics, &KSCATEGORY_AUDIO, L"KSCATEGORY_AUDIO");
    TestInterfaceClass(statics, &GUID_DEVINTERFACE_BLUETOOTH, L"Bluetooth Device Interface");

    // 换个思路：从 GetDeviceSelector 得到的 AQS 字符串里找线索
    // DeviceSelector 找的是 KSCATEGORY_AUDIO + Bluetooth ServiceGuid = A2DP Source
    // 那应该是一个 KS 音频接口，并且有蓝牙服务属性

    statics->lpVtbl->Release(statics);
    RoUninitialize();
    printf("\nDone\n");
    return 0;
}

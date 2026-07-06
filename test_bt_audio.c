// test_bt_audio.c - 测试蓝牙音频连接
#include <windows.h>
#include <roapi.h>
#include <inspectable.h>
#include <winstring.h>
#include <setupapi.h>
#include <initguid.h>
#include <stdio.h>

// KSCATEGORY_AUDIO
DEFINE_GUID(KSCATEGORY_AUDIO_GUID,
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

int main() {
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    printf("RoInitialize: 0x%08X\n", hr);

    // 枚举 KSCATEGORY_AUDIO 设备
    HDEVINFO hDevInfo = SetupDiGetClassDevsW(&KSCATEGORY_AUDIO_GUID, NULL, NULL,
        DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    printf("SetupDiGetClassDevs: %p\n", hDevInfo);

    SP_DEVICE_INTERFACE_DATA ifData;
    ifData.cbSize = sizeof(ifData);

    printf("\n=== Audio Devices ===\n");
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(hDevInfo, NULL, &KSCATEGORY_AUDIO_GUID, i, &ifData); i++) {
        DWORD requiredSize = 0;
        SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, NULL, 0, &requiredSize, NULL);
        if (requiredSize == 0) continue;

        BYTE* detailBuf = (BYTE*)malloc(requiredSize);
        SP_DEVICE_INTERFACE_DETAIL_DATA_W* pDetail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W*)detailBuf;
        pDetail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

        SP_DEVINFO_DATA devInfo;
        devInfo.cbSize = sizeof(devInfo);

        if (SetupDiGetDeviceInterfaceDetailW(hDevInfo, &ifData, pDetail, requiredSize, &requiredSize, &devInfo)) {
            WCHAR friendlyName[256] = {0};
            DWORD regType = 0, bytes = 0;
            SetupDiGetDeviceRegistryPropertyW(hDevInfo, &devInfo, SPDRP_FRIENDLYNAME,
                &regType, (PBYTE)friendlyName, sizeof(friendlyName), &bytes);

            printf("[%d] %ws\n    Path: %ws\n", i, friendlyName, pDetail->DevicePath);
        }
        free(detailBuf);
    }

    SetupDiDestroyDeviceInfoList(hDevInfo);
    RoUninitialize();
    return 0;
}

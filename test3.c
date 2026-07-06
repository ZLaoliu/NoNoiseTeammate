// test3.c - 枚举 BTHENUM 设备并测试 TryCreateFromId
#include <windows.h>
#include <roapi.h>
#include <inspectable.h>
#include <winstring.h>
#include <setupapi.h>
#include <initguid.h>
#include <devpkey.h>
#include <stdio.h>
#include <bthdef.h>
#include <bluetoothapis.h>
#include <cfgmgr32.h>

DEFINE_GUID(GUID_DEVINTERFACE_BLUETOOTH,
    0x0850302A, 0xB344, 0x4FDA, 0x9B, 0xE9, 0x60, 0x3F, 0xB6, 0x68, 0x21, 0x03);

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

int main() {
    RoInitialize(RO_INIT_MULTITHREADED);

    HSTRING className = MakeHString(L"Windows.Media.Audio.AudioPlaybackConnection");
    IAPCStatics* statics = NULL;
    RoGetActivationFactory(className, &IID_IAPCStatics, (void**)&statics);
    WindowsDeleteString(className);

    if (!statics) { printf("Failed to get statics\n"); return 1; }

    // 枚举所有 BTHENUM 设备 (通过 SetupDi 枚举蓝牙设备)
    // 换个方法：用 BluetoothEnumerateInstalledServices 或者直接枚举 BTHENUM
    // 让我们试试用 SetupDi 枚举所有设备，筛选 BTHENUM 路径

    HDEVINFO hDevInfo = SetupDiGetClassDevsW(NULL, L"BTHENUM", NULL,
        DIGCF_ALLCLASSES | DIGCF_PRESENT);

    printf("BTHENUM devices:\n");
    SP_DEVINFO_DATA devInfo;
    devInfo.cbSize = sizeof(devInfo);

    for (DWORD i = 0; SetupDiEnumDeviceInfo(hDevInfo, i, &devInfo); i++) {
        WCHAR friendlyName[256] = {0};
        WCHAR hardwareId[512] = {0};
        DWORD regType = 0, bytes = 0;

        SetupDiGetDeviceRegistryPropertyW(hDevInfo, &devInfo, SPDRP_FRIENDLYNAME,
            &regType, (PBYTE)friendlyName, sizeof(friendlyName), &bytes);

        // 过滤 A2DP SNK 相关设备
        if (wcsstr(friendlyName, L"A2DP") || wcsstr(friendlyName, L"蓝牙") ||
            wcsstr(friendlyName, L"iQOO")) {

            // 获取设备实例 ID
            WCHAR instanceId[256] = {0};
            CONFIGRET cr = CM_Get_Device_IDW(devInfo.DevInst, instanceId, 256, 0);

            printf("  [%d] %ws\n", i, friendlyName);
            printf("      InstanceId: %ws\n", instanceId);

            // 试试 TryCreateFromId (用 InstanceId)
            HSTRING hsId = MakeHString(instanceId);
            BOOLEAN created = FALSE;
            void* conn = NULL;
            HRESULT hr = statics->lpVtbl->TryCreateFromId(statics, hsId, &created, &conn);
            printf("      TryCreateFromId(InstanceId): hr=0x%08X, created=%d\n", hr, created);
            WindowsDeleteString(hsId);
            if (conn) {
                printf("      SUCCESS! 连接对象已创建!\n");
                // 打印接口 IID
                typedef HRESULT (STDMETHODCALLTYPE *GetIids_t)(void*, ULONG*, IID**);
                GetIids_t getIids = *(GetIids_t*)(*(void**)conn + 3 * sizeof(void*));
                ULONG iidCount = 0;
                IID* iids = NULL;
                if (SUCCEEDED(getIids(conn, &iidCount, &iids))) {
                    for (ULONG j = 0; j < iidCount; j++) {
                        printf("        IID[%d]: %08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X\n",
                            j, iids[j].Data1, iids[j].Data2, iids[j].Data3,
                            iids[j].Data4[0], iids[j].Data4[1], iids[j].Data4[2], iids[j].Data4[3],
                            iids[j].Data4[4], iids[j].Data4[5], iids[j].Data4[6], iids[j].Data4[7]);
                    }
                    CoTaskMemFree(iids);
                }
                // 释放
                typedef ULONG (STDMETHODCALLTYPE *Release_t)(void*);
                Release_t release = *(Release_t*)(*(void**)conn + 2 * sizeof(void*));
                release(conn);
            }
        }
    }

    SetupDiDestroyDeviceInfoList(hDevInfo);
    statics->lpVtbl->Release(statics);
    RoUninitialize();
    printf("Done\n");
    return 0;
}

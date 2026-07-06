// test_ro.c - 测试 WinRT AudioPlaybackConnection (纯C版本)
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <stdio.h>

// 手动定义 IInspectable 接口
typedef struct IInspectableVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IInspectable* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(IInspectable* This);
    ULONG (STDMETHODCALLTYPE *Release)(IInspectable* This);
    HRESULT (STDMETHODCALLTYPE *GetIids)(IInspectable* This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(IInspectable* This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(IInspectable* This, TrustLevel *trustLevel);
} IInspectableVtbl;

struct IInspectable { IInspectableVtbl* lpVtbl; };

int main() {
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    printf("RoInitialize: 0x%08X\n", hr);
    if (FAILED(hr)) return 1;

    // 创建 HSTRING
    HSTRING_HEADER header;
    HSTRING className;
    PCWSTR classNameStr = L"Windows.Media.Audio.AudioPlaybackConnection";
    hr = WindowsCreateStringReference(classNameStr, (UINT32)wcslen(classNameStr), &header, &className);
    printf("WindowsCreateStringReference: 0x%08X\n", hr);

    // 获取激活工厂 (IInspectable)
    IInspectable* inspectable = NULL;
    IID iidInspectable = { 0xAF86E2E0, 0xB12D, 0x4C6A,
        { 0x9C, 0x5A, 0xD7, 0xAA, 0x65, 0x10, 0x1E, 0x90 } }; // IID_IInspectable
    
    hr = RoGetActivationFactory(className, &iidInspectable, (void**)&inspectable);
    printf("RoGetActivationFactory: 0x%08X, ptr=%p\n", hr, inspectable);
    
    if (SUCCEEDED(hr) && inspectable) {
        // 获取 IID 列表
        ULONG iidCount = 0;
        IID* iids = NULL;
        hr = inspectable->lpVtbl->GetIids(inspectable, &iidCount, &iids);
        printf("GetIids: hr=0x%08X, count=%d\n", hr, iidCount);
        for (ULONG i = 0; i < iidCount; i++) {
            printf("  IID[%d]: %08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X\n",
                i, iids[i].Data1, iids[i].Data2, iids[i].Data3,
                iids[i].Data4[0], iids[i].Data4[1], iids[i].Data4[2], iids[i].Data4[3],
                iids[i].Data4[4], iids[i].Data4[5], iids[i].Data4[6], iids[i].Data4[7]);
        }
        CoTaskMemFree(iids);

        // 获取 runtime class name
        HSTRING className2 = NULL;
        hr = inspectable->lpVtbl->GetRuntimeClassName(inspectable, &className2);
        printf("GetRuntimeClassName: hr=0x%08X\n", hr);
        if (SUCCEEDED(hr)) {
            UINT32 len = 0;
            PCWSTR str = WindowsGetStringRawBuffer(className2, &len);
            printf("  Name: %.*ls\n", len, str);
            WindowsDeleteString(className2);
        }

        inspectable->lpVtbl->Release(inspectable);
    }

    RoUninitialize();
    printf("Done\n");
    return 0;
}

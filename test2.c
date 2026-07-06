// test2.c - 测试 AudioPlaybackConnection 静态方法
#include <windows.h>
#include <roapi.h>
#include <inspectable.h>
#include <winstring.h>
#include <stdio.h>

// IAudioPlaybackConnectionStatics vtbl (只定义我们需要的方法)
typedef struct IAPCStaticsVtbl {
    // IUnknown
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG (STDMETHODCALLTYPE *Release)(void* This);
    // IInspectable
    HRESULT (STDMETHODCALLTYPE *GetIids)(void* This, ULONG *iidCount, IID **iids);
    HRESULT (STDMETHODCALLTYPE *GetRuntimeClassName)(void* This, HSTRING *className);
    HRESULT (STDMETHODCALLTYPE *GetTrustLevel)(void* This, TrustLevel *trustLevel);
    // IAudioPlaybackConnectionStatics
    HRESULT (STDMETHODCALLTYPE *GetDeviceSelector)(void* This, HSTRING* result);
    HRESULT (STDMETHODCALLTYPE *TryCreateFromId)(void* This, HSTRING deviceId, BOOLEAN* result, void** connection);
} IAPCStaticsVtbl;
typedef struct { IAPCStaticsVtbl* lpVtbl; } IAPCStatics;

int main() {
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    printf("RoInitialize: 0x%08X\n", hr);

    HSTRING_HEADER header;
    HSTRING className;
    PCWSTR classNameStr = L"Windows.Media.Audio.AudioPlaybackConnection";
    WindowsCreateStringReference(classNameStr, (UINT32)wcslen(classNameStr), &header, &className);

    IID iidStatics = { 0xE60963A2, 0x69E6, 0x5FFC,
        { 0x9E, 0x13, 0x82, 0x4A, 0x85, 0x21, 0x3D, 0xAF } };

    IAPCStatics* statics = NULL;
    hr = RoGetActivationFactory(className, &iidStatics, (void**)&statics);
    printf("RoGetActivationFactory(statics): 0x%08X, ptr=%p\n", hr, statics);

    if (SUCCEEDED(hr) && statics) {
        // 测试 GetDeviceSelector
        HSTRING selector = NULL;
        hr = statics->lpVtbl->GetDeviceSelector(statics, &selector);
        printf("GetDeviceSelector: hr=0x%08X\n", hr);
        if (SUCCEEDED(hr)) {
            UINT32 len = 0;
            PCWSTR str = WindowsGetStringRawBuffer(selector, &len);
            printf("  Selector: %.*ls\n", len, str);
            WindowsDeleteString(selector);
        }
        
        // 获取 statics 的所有接口 IID
        ULONG iidCount = 0;
        IID* iids = NULL;
        hr = statics->lpVtbl->GetIids(statics, &iidCount, &iids);
        printf("GetIids: count=%d\n", iidCount);
        for (ULONG i = 0; i < iidCount; i++) {
            printf("  IID[%d]: %08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X\n",
                i, iids[i].Data1, iids[i].Data2, iids[i].Data3,
                iids[i].Data4[0], iids[i].Data4[1], iids[i].Data4[2], iids[i].Data4[3],
                iids[i].Data4[4], iids[i].Data4[5], iids[i].Data4[6], iids[i].Data4[7]);
        }
        CoTaskMemFree(iids);
        
        statics->lpVtbl->Release(statics);
    }

    RoUninitialize();
    printf("Done\n");
    return 0;
}

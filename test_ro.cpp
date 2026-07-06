// test_ro.cpp - 测试 WinRT AudioPlaybackConnection
#include <windows.h>
#include <roapi.h>
#include <winstring.h>
#include <stdio.h>
#include <wrl/client.h>

using namespace Microsoft::WRL;

int main() {
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);
    printf("RoInitialize: 0x%08X\n", hr);
    if (FAILED(hr)) return 1;

    // 激活 AudioPlaybackConnection 静态接口
    HSTRING_HEADER header;
    HSTRING className;
    PCWSTR classNameStr = L"Windows.Media.Audio.AudioPlaybackConnection";
    hr = WindowsCreateStringReference(classNameStr, (UINT32)wcslen(classNameStr), &header, &className);
    printf("WindowsCreateStringReference: 0x%08X\n", hr);

    ComPtr<IInspectable> inspectable;
    hr = RoGetActivationFactory(className, IID_PPV_ARGS(&inspectable));
    printf("RoGetActivationFactory: 0x%08X\n", hr);
    
    if (inspectable) {
        // 获取 IID 列表
        ULONG iidCount = 0;
        IID* iids = nullptr;
        hr = inspectable->GetIids(&iidCount, &iids);
        printf("GetIids: hr=0x%08X, count=%d\n", hr, iidCount);
        for (ULONG i = 0; i < iidCount; i++) {
            printf("  IID[%d]: %08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X\n",
                i, iids[i].Data1, iids[i].Data2, iids[i].Data3,
                iids[i].Data4[0], iids[i].Data4[1], iids[i].Data4[2], iids[i].Data4[3],
                iids[i].Data4[4], iids[i].Data4[5], iids[i].Data4[6], iids[i].Data4[7]);
        }
        CoTaskMemFree(iids);

        // 获取 runtime class name
        HSTRING className2;
        hr = inspectable->GetRuntimeClassName(&className2);
        if (SUCCEEDED(hr)) {
            UINT32 len = 0;
            PCWSTR str = WindowsGetStringRawBuffer(className2, &len);
            printf("RuntimeClassName: %.*ls\n", len, str);
            WindowsDeleteString(className2);
        }
    }

    RoUninitialize();
    return 0;
}

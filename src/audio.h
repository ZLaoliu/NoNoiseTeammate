#pragma once
// audio.h - 蓝牙音频音量控制
// 通过 WASAPI 控制“手机蓝牙音频”所在渲染端点/会话的主音量，
// 实现与系统其他声音相互独立。
#include "app.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <string>
#include <mutex>

namespace audio {

// 蓝牙音频音量控制
// 优先绑定到蓝牙音频会话（ISimpleAudioVolume），其次绑定到蓝牙渲染端点
//（IAudioEndpointVolume）。两者都只对手机传来的音频生效，不干扰系统音量。
//
// 线程安全：绑定在后台线程进行，而 UI 滑块线程会并发调用 SetVolume/GetVolume。
// 所有访问 sessionVolume_/endpointVolume_/sessionControl_/enumerator_ 的方法都加锁，
// 避免跨线程竞态导致的访问违规崩溃。
class BtVolumeControl {
public:
    BtVolumeControl();
    ~BtVolumeControl();

    // 根据蓝牙设备名称/地址查找并绑定到对应的音频渲染端点或会话
    bool BindToDevice(const std::wstring& deviceName, const std::wstring& btAddr);

    // 设置音量 (0.0 - 1.0)
    bool SetVolume(float v);

    // 获取当前音量
    float GetVolume();

    // 是否已绑定
    bool IsBound() const {
        std::lock_guard<std::recursive_mutex> lk(mtx_);
        return endpointVolume_ != nullptr || sessionVolume_ != nullptr;
    }

    // 释放资源
    void Release();

private:
    bool FindEndpoint(const std::wstring& deviceName, const std::wstring& btAddr);
    bool FindSession();

    mutable std::recursive_mutex mtx_;
    IMMDeviceEnumerator* enumerator_ = nullptr;
    IAudioEndpointVolume* endpointVolume_ = nullptr;
    ISimpleAudioVolume* sessionVolume_ = nullptr;
    IAudioSessionControl* sessionControl_ = nullptr;
    std::wstring lastDeviceName_;
};

} // namespace audio

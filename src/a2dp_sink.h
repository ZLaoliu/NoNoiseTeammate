#pragma once
// a2dp_sink.h - 纯软件 A2DP Sink 实现
// 使用 Winsock Bluetooth L2CAP socket + SBC 解码
#include "app.h"
#include <windows.h>
#include <winsock2.h>
#include <ws2bth.h>
#include <bluetoothapis.h>
#include <string>
#include <thread>
#include <mutex>
#include <atomic>
#include <vector>

#pragma comment(lib, "ws2_32.lib")

namespace a2dp {

// 音频回调：解码后的 PCM 数据
typedef void (*AudioCallback)(const short* pcm, int frames, int sampleRate, int channels, void* userData);

class A2dpSink {
public:
    A2dpSink();
    ~A2dpSink();

    bool Start(AudioCallback callback, void* userData);
    void Stop();
    bool IsRunning() const { return running_; }
    bool IsStreaming() const { return streaming_; }
    std::wstring GetDeviceName() const { return peerName_; }

private:
    void AcceptThread();    // AVDTP 信令通道 accept
    void MediaAcceptThread(); // 媒体通道 accept
    void HandleAvdtp(SOCKET s);
    void HandleMedia(SOCKET s);

    // 服务管理：停止/恢复 BthAVdtpService 以释放 PSM
    bool StopBthAvdtpService();
    void RestoreBthAvdtpService();
    bool serviceWasRunning_ = false;

    std::atomic<bool> running_{false};
    std::atomic<bool> streaming_{false};
    std::thread acceptTh_;
    std::thread mediaAcceptTh_;
    std::thread streamTh_;

    SOCKET avdtpSock_ = INVALID_SOCKET; // PSM 0x19 - 信令
    SOCKET mediaSock_ = INVALID_SOCKET; // PSM 0x1B - 媒体

    uint64_t peerAddr_ = 0;
    std::wstring peerName_;

    AudioCallback audioCallback_ = nullptr;
    void* userData_ = nullptr;

    // AVDTP 状态
    int avdtpState_ = 0; // 0=idle, 1=configured, 2=open, 3=streaming
    int sbcSampleRate_ = 44100;
    int sbcChannels_ = 2;
};

} // namespace a2dp

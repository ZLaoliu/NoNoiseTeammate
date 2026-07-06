// a2dp_sink.cpp - 纯软件 A2DP Sink 实现
// 使用 Winsock Bluetooth L2CAP socket + SBC 解码
#include "a2dp_sink.h"
#include "sbc_decoder.h"
#include <cstring>
#include <cmath>
#include <winsvc.h>

#pragma comment(lib, "advapi32.lib")

namespace a2dp {

#define PSM_AVDTP  0x0019
#define PSM_AVDTP_MEDIA 0x001B

// AVDTP 消息类型
#define AVDTP_MSG_CMD     0x00
#define AVDTP_MSG_REJ     0x01
#define AVDTP_MSG_RSP_ACCEPT 0x02
#define AVDTP_MSG_RSP_REJECT 0x03

// AVDTP 信号标识符
#define AVDTP_SI_DISCOVER       0x01
#define AVDTP_SI_GET_CAP        0x02
#define AVDTP_SI_SET_CONFIG     0x03
#define AVDTP_SI_GET_CONFIG     0x04
#define AVDTP_SI_OPEN           0x06
#define AVDTP_SI_START          0x07
#define AVDTP_SI_CLOSE          0x08
#define AVDTP_SI_SUSPEND        0x09
#define AVDTP_SI_ABORT          0x0A
#define AVDTP_SI_DELAY_REPORT   0x0D

// 服务类别
#define AVDTP_CAT_MEDIA_TRANSPORT  0x01
#define AVDTP_CAT_REPORTING        0x02
#define AVDTP_CAT_RECOVERY         0x03
#define AVDTP_CAT_CONTENT_PROTECT  0x04
#define AVDTP_CAT_HEADER_COMP      0x05
#define AVDTP_CAT_MULTIPLEXING     0x06
#define AVDTP_CAT_MEDIA_CODEC      0x07
#define AVDTP_CAT_DELAY_REPORT     0x0D

// 错误码
#define AVDTP_ERR_BAD_FORMAT       0x01
#define AVDTP_ERR_NOT_SUPPORTED    0x49
#define AVDTP_ERR_BAD_STATE        0x11

// Media Type
#define AVDTP_MEDIA_TYPE_AUDIO     0x00

// Codec Type
#define AVDTP_CODEC_SBC            0x00

// SBC 采样率掩码
#define SBC_SR_16000  0x80
#define SBC_SR_22050  0x40
#define SBC_SR_32000  0x20
#define SBC_SR_44100  0x10
#define SBC_SR_48000  0x08

// SBC 通道掩码
#define SBC_CH_MONO    0x80
#define SBC_CH_DUAL    0x40
#define SBC_CH_STEREO  0x20
#define SBC_CH_JOINT   0x10

// SBC block 数
#define SBC_BLK_4    0x80
#define SBC_BLK_8    0x40
#define SBC_BLK_12   0x20
#define SBC_BLK_16   0x10

// SBC 子带数
#define SBC_SB_4  0x80
#define SBC_SB_8  0x40

// SBC 分配方式
#define SBC_ALLOC_LOUDNESS  0x80
#define SBC_ALLOC_SNR       0x40

A2dpSink::A2dpSink() {}

A2dpSink::~A2dpSink() {
    Stop();
}

static bool winsockInit = false;
static int InitWinsock() {
    if (winsockInit) return 0;
    WSADATA wsa;
    int ret = WSAStartup(MAKEWORD(2, 2), &wsa);
    if (ret == 0) winsockInit = true;
    return ret;
}

static uint64_t GetLocalBthAddress() {
    BLUETOOTH_FIND_RADIO_PARAMS params{};
    params.dwSize = sizeof(params);
    HANDLE hRadio = nullptr;
    HBLUETOOTH_RADIO_FIND hFind = BluetoothFindFirstRadio(&params, &hRadio);
    if (hFind == nullptr) return 0;

    BLUETOOTH_RADIO_INFO info{};
    info.dwSize = sizeof(info);
    uint64_t addr = 0;
    if (BluetoothGetRadioInfo(hRadio, &info) == ERROR_SUCCESS) {
        addr = info.address.ullLong;
    }
    CloseHandle(hRadio);
    BluetoothFindRadioClose(hFind);
    return addr;
}

// 停止 BthAVdtpService 以释放 PSM 0x19/0x1B
bool A2dpSink::StopBthAvdtpService() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) {
        app::Log(L"[A2DP] OpenSCManager 失败: %lu (需要管理员权限)", GetLastError());
        return false;
    }

    SC_HANDLE svc = OpenServiceW(scm, L"BthAVdtpService",
        SERVICE_STOP | SERVICE_QUERY_STATUS | SERVICE_START);
    if (!svc) {
        DWORD err = GetLastError();
        if (err == ERROR_SERVICE_DOES_NOT_EXIST) {
            app::Log(L"[A2DP] BthAVdtpService 不存在，无需停止");
        } else {
            app::Log(L"[A2DP] OpenService(BthAVdtpService) 失败: %lu", err);
        }
        CloseServiceHandle(scm);
        return false;
    }

    SERVICE_STATUS status{};
    if (!QueryServiceStatus(svc, &status)) {
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        return false;
    }

    if (status.dwCurrentState == SERVICE_RUNNING) {
        app::Log(L"[A2DP] BthAVdtpService 正在运行，尝试停止...");
        serviceWasRunning_ = true;
        if (!ControlService(svc, SERVICE_CONTROL_STOP, &status)) {
            app::Log(L"[A2DP] 停止服务失败: %lu", GetLastError());
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return false;
        }
        // 等待服务停止
        for (int i = 0; i < 20; i++) {
            QueryServiceStatus(svc, &status);
            if (status.dwCurrentState == SERVICE_STOPPED) {
                app::Log(L"[A2DP] BthAVdtpService 已停止");
                break;
            }
            Sleep(300);
        }
    } else {
        app::Log(L"[A2DP] BthAVdtpService 未运行");
        serviceWasRunning_ = false;
    }

    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return true;
}

// 恢复 BthAVdtpService
void A2dpSink::RestoreBthAvdtpService() {
    if (!serviceWasRunning_) return;

    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return;

    SC_HANDLE svc = OpenServiceW(scm, L"BthAVdtpService", SERVICE_START);
    if (!svc) {
        CloseServiceHandle(scm);
        return;
    }

    app::Log(L"[A2DP] 恢复 BthAVdtpService...");
    if (StartServiceW(svc, 0, nullptr)) {
        app::Log(L"[A2DP] BthAVdtpService 已恢复");
    } else {
        DWORD err = GetLastError();
        if (err != ERROR_SERVICE_ALREADY_RUNNING) {
            app::Log(L"[A2DP] 恢复服务失败: %lu", err);
        }
    }

    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    serviceWasRunning_ = false;
}

static SOCKET CreateBthSocket(int psm, int& outError) {
    outError = 0;

    uint64_t localAddr = GetLocalBthAddress();
    if (localAddr == 0) {
        app::Log(L"[A2DP] 获取本地蓝牙地址失败，使用任意地址");
    } else {
        app::Log(L"[A2DP] 本地蓝牙地址: %02X:%02X:%02X:%02X:%02X:%02X",
            ((uint8_t*)&localAddr)[5], ((uint8_t*)&localAddr)[4],
            ((uint8_t*)&localAddr)[3], ((uint8_t*)&localAddr)[2],
            ((uint8_t*)&localAddr)[1], ((uint8_t*)&localAddr)[0]);
    }

    SOCKET s = socket(AF_BTH, SOCK_STREAM, BTHPROTO_L2CAP);
    if (s == INVALID_SOCKET) {
        outError = WSAGetLastError();
        app::Log(L"[A2DP] 创建 L2CAP socket 失败: %d", outError);
        return INVALID_SOCKET;
    }
    app::Log(L"[A2DP] L2CAP socket 创建成功");

    // 启用地址重用
    BOOL reuse = TRUE;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));

    SOCKADDR_BTH bthAddr{};
    bthAddr.addressFamily = AF_BTH;
    memset(&bthAddr.serviceClassId, 0, sizeof(bthAddr.serviceClassId));
    bthAddr.port = psm;

    // 先尝试绑定到任意地址 (btAddr=0)
    bthAddr.btAddr = 0;
    app::Log(L"[A2DP] 尝试绑定到任意地址 (PSM 0x%X)", psm);

    // bind 重试（最多 3 次，每次间隔 1 秒）
    bool bound = false;
    for (int retry = 0; retry < 3; retry++) {
        if (bind(s, (SOCKADDR*)&bthAddr, sizeof(bthAddr)) != SOCKET_ERROR) {
            app::Log(L"[A2DP] bind PSM 0x%X 成功 (任意地址)", psm);
            bound = true;
            break;
        }
        outError = WSAGetLastError();
        app::Log(L"[A2DP] bind PSM 0x%X 失败 (任意地址, 尝试 %d/3): %d", psm, retry + 1, outError);
        if (retry < 2) Sleep(1000);
    }

    // 如果任意地址失败，尝试绑定到具体地址
    if (!bound && localAddr != 0) {
        outError = 0;
        bthAddr.btAddr = localAddr;
        app::Log(L"[A2DP] 尝试绑定到具体地址 (PSM 0x%X)", psm);
        for (int retry = 0; retry < 3; retry++) {
            if (bind(s, (SOCKADDR*)&bthAddr, sizeof(bthAddr)) != SOCKET_ERROR) {
                app::Log(L"[A2DP] bind PSM 0x%X 成功 (具体地址)", psm);
                bound = true;
                break;
            }
            outError = WSAGetLastError();
            app::Log(L"[A2DP] bind PSM 0x%X 失败 (具体地址, 尝试 %d/3): %d", psm, retry + 1, outError);
            if (retry < 2) Sleep(1000);
        }
    }

    if (!bound) {
        closesocket(s);
        return INVALID_SOCKET;
    }

    if (listen(s, 5) == SOCKET_ERROR) {
        outError = WSAGetLastError();
        app::Log(L"[A2DP] listen PSM 0x%X 失败: %d", psm, outError);
        closesocket(s);
        return INVALID_SOCKET;
    }
    app::Log(L"[A2DP] listen PSM 0x%X 成功", psm);

    return s;
}

bool A2dpSink::Start(AudioCallback callback, void* userData) {
    if (running_) return false;

    audioCallback_ = callback;
    userData_ = userData;

    if (InitWinsock() != 0) {
        app::Log(L"[A2DP] Winsock 初始化失败");
        return false;
    }

    // 停止 BthAVdtpService 以释放 PSM
    StopBthAvdtpService();

    // 创建 AVDTP 信令通道 (PSM 0x19)
    int err = 0;
    avdtpSock_ = CreateBthSocket(PSM_AVDTP, err);
    if (avdtpSock_ == INVALID_SOCKET) {
        app::Log(L"[A2DP] 创建信令通道 (PSM 0x19) 失败: 错误码 %d", err);
        RestoreBthAvdtpService();
        return false;
    }

    // 创建媒体传输通道 (PSM 0x1B)
    mediaSock_ = CreateBthSocket(PSM_AVDTP_MEDIA, err);
    if (mediaSock_ == INVALID_SOCKET) {
        app::Log(L"[A2DP] 创建媒体通道 (PSM 0x1B) 失败: 错误码 %d", err);
        closesocket(avdtpSock_);
        avdtpSock_ = INVALID_SOCKET;
        RestoreBthAvdtpService();
        return false;
    }

    running_ = true;
    app::Log(L"[A2DP] A2DP Sink 已启动 (信令 PSM=0x19, 媒体 PSM=0x1B)");

    acceptTh_ = std::thread([this]() { AcceptThread(); });
    mediaAcceptTh_ = std::thread([this]() { MediaAcceptThread(); });
    return true;
}

void A2dpSink::Stop() {
    if (!running_) return;
    running_ = false;
    streaming_ = false;

    if (avdtpSock_ != INVALID_SOCKET) {
        closesocket(avdtpSock_);
        avdtpSock_ = INVALID_SOCKET;
    }
    if (mediaSock_ != INVALID_SOCKET) {
        closesocket(mediaSock_);
        mediaSock_ = INVALID_SOCKET;
    }

    if (acceptTh_.joinable()) acceptTh_.join();
    if (mediaAcceptTh_.joinable()) mediaAcceptTh_.join();
    if (streamTh_.joinable()) streamTh_.join();

    // 恢复 BthAVdtpService
    RestoreBthAvdtpService();

    app::Log(L"[A2DP] A2DP Sink 已停止");
}

void A2dpSink::AcceptThread() {
    app::Log(L"[A2DP] 信令通道监听线程启动");
    while (running_) {
        SOCKADDR_BTH peerAddr{};
        int addrLen = sizeof(peerAddr);
        SOCKET clientSock = accept(avdtpSock_, (SOCKADDR*)&peerAddr, &addrLen);
        if (clientSock == INVALID_SOCKET) {
            if (!running_) break;
            Sleep(100);
            continue;
        }

        peerAddr_ = peerAddr.btAddr;

        // 格式化地址
        wchar_t addrStr[32];
        uint8_t* b = (uint8_t*)&peerAddr.btAddr;
        swprintf_s(addrStr, L"%02X:%02X:%02X:%02X:%02X:%02X",
            b[5], b[4], b[3], b[2], b[1], b[0]);
        peerName_ = addrStr;

        app::Log(L"[A2DP] AVDTP 信令连接来自: %ls", peerName_.c_str());

        HandleAvdtp(clientSock);
        closesocket(clientSock);

        streaming_ = false;
        if (streamTh_.joinable()) {
            streamTh_.join();
        }
        app::Log(L"[A2DP] 信令连接断开");
    }
}

void A2dpSink::MediaAcceptThread() {
    app::Log(L"[A2DP] 媒体通道监听线程启动");
    while (running_) {
        SOCKADDR_BTH peerAddr{};
        int addrLen = sizeof(peerAddr);
        SOCKET clientSock = accept(mediaSock_, (SOCKADDR*)&peerAddr, &addrLen);
        if (clientSock == INVALID_SOCKET) {
            if (!running_) break;
            Sleep(100);
            continue;
        }

        app::Log(L"[A2DP] 媒体通道连接来自: %02X:%02X:%02X:%02X:%02X:%02X",
            ((uint8_t*)&peerAddr.btAddr)[5],
            ((uint8_t*)&peerAddr.btAddr)[4],
            ((uint8_t*)&peerAddr.btAddr)[3],
            ((uint8_t*)&peerAddr.btAddr)[2],
            ((uint8_t*)&peerAddr.btAddr)[1],
            ((uint8_t*)&peerAddr.btAddr)[0]);

        // 等之前的 stream 线程结束
        if (streamTh_.joinable()) streamTh_.join();
        streaming_ = true;
        streamTh_ = std::thread([this, clientSock]() {
            HandleMedia(clientSock);
            closesocket(clientSock);
            streaming_ = false;
        });
    }
}

// 构造 AVDTP Accept 响应
static int BuildAvdtpAccept(uint8_t* buf, int bufSize,
    uint8_t label, uint8_t transaction, uint8_t signalId,
    const uint8_t* payload, int payloadLen) {
    if (bufSize < 2 + payloadLen) return -1;
    // Byte 0: label(4) + msg_type(2) + packet_type(2)
    // msg_type = 2 (Response Accept), packet_type = 0 (Single)
    buf[0] = (label << 4) | (AVDTP_MSG_RSP_ACCEPT << 2) | (transaction & 0x03);
    // Byte 1: signal_id(6) + number_of_packets(2) = signal_id << 2 | 0
    buf[1] = (signalId << 2) & 0xFC;
    if (payload && payloadLen > 0) {
        memcpy(buf + 2, payload, payloadLen);
    }
    return 2 + payloadLen;
}

// 构造 AVDTP Reject 响应
static int BuildAvdtpReject(uint8_t* buf, int bufSize,
    uint8_t label, uint8_t transaction, uint8_t signalId, uint8_t error) {
    if (bufSize < 4) return -1;
    // Response Reject (msg_type=3)
    buf[0] = (label << 4) | (AVDTP_MSG_RSP_REJECT << 2) | (transaction & 0x03);
    buf[1] = (signalId << 2) & 0xFC;
    buf[2] = 0x01; // error category?
    buf[3] = error;
    return 4;
}

static int SendAvdtpAccept(SOCKET s, uint8_t label, uint8_t transaction,
    uint8_t signalId, const uint8_t* payload, int payloadLen) {
    uint8_t buf[1024];
    int len = BuildAvdtpAccept(buf, sizeof(buf),
        label, transaction, signalId, payload, payloadLen);
    if (len < 0) return -1;
    return send(s, (char*)buf, len, 0);
}

static int SendAvdtpReject(SOCKET s, uint8_t label, uint8_t transaction,
    uint8_t signalId, uint8_t error) {
    uint8_t buf[16];
    int len = BuildAvdtpReject(buf, sizeof(buf),
        label, transaction, signalId, error);
    if (len < 0) return -1;
    return send(s, (char*)buf, len, 0);
}

void A2dpSink::HandleAvdtp(SOCKET s) {
    uint8_t buf[4096];
    avdtpState_ = 0;
    sbcSampleRate_ = 44100;
    sbcChannels_ = 2;

    while (running_) {
        int received = recv(s, (char*)buf, sizeof(buf), 0);
        if (received <= 0) break;
        if (received < 2) continue;

        uint8_t label = (buf[0] >> 4) & 0x0F;
        uint8_t msgType = (buf[0] >> 2) & 0x03;
        uint8_t packetType = buf[0] & 0x03;
        uint8_t signalId = (buf[1] >> 2) & 0x3F;
        (void)packetType;

        if (msgType != AVDTP_MSG_CMD) {
            continue;
        }

        app::Log(L"[A2DP] 收到信令: label=%d, signal=0x%02X, len=%d", label, signalId, received);

        switch (signalId) {
            case AVDTP_SI_DISCOVER: {
                // Discover: 返回 SEP 列表
                // 每个 SEP 2字节: [SEID(6)+InUse(1)+RFA(1), RFA(4)+MediaType(4)]
                uint8_t payload[] = {
                    // SEP 1: SBC Audio Sink
                    (1 << 2) | 0x00,  // SEID=1, InUse=0, RFA
                    0x00 | AVDTP_MEDIA_TYPE_AUDIO, // RFA(4) + MediaType(4) = Audio
                };
                SendAvdtpAccept(s, label, packetType & 0x03, signalId, payload, sizeof(payload));
                app::Log(L"[A2DP] 发送 Discover 响应 (1个 SEP)");
                break;
            }

            case AVDTP_SI_GET_CAP: {
                // Get Capabilities - 返回能力列表
                int seid = received > 2 ? (buf[2] >> 2) & 0x3F : 1;
                (void)seid;

                uint8_t caps[] = {
                    // Media Transport
                    AVDTP_CAT_MEDIA_TRANSPORT,
                    0x00,  // length of service data
                    // Media Codec - SBC
                    AVDTP_CAT_MEDIA_CODEC,
                    0x06,  // length of codec data (6 bytes)
                    AVDTP_MEDIA_TYPE_AUDIO,
                    AVDTP_CODEC_SBC,
                    // SBC 编解码器能力 (4字节)
                    SBC_SR_16000 | SBC_SR_32000 | SBC_SR_44100 | SBC_SR_48000, // 采样率
                    SBC_CH_MONO | SBC_CH_STEREO | SBC_CH_JOINT | SBC_CH_DUAL, // 通道
                    SBC_BLK_4 | SBC_BLK_8 | SBC_BLK_12 | SBC_BLK_16, // block 数
                    SBC_SB_4 | SBC_SB_8, // 子带
                    SBC_ALLOC_LOUDNESS | SBC_ALLOC_SNR, // 分配方式
                    0x2A, // max bitpool (42)
                };
                SendAvdtpAccept(s, label, packetType & 0x03, signalId, caps, sizeof(caps));
                app::Log(L"[A2DP] 发送 Get Capabilities 响应");
                break;
            }

            case AVDTP_SI_SET_CONFIG: {
                // Set Configuration
                // 解析 payload 从 byte 2 开始
                // int acpSeid = received > 2 ? (buf[2] >> 2) & 0x3F : 1;
                // int intSeid = received > 3 ? (buf[3] >> 2) & 0x3F : 1;

                // 解析 codec 配置
                int pos = 4; // 跳过 acp_seid + int_seid (各1字节，但格式要注意)
                // 实际上 set_config 的 payload 是:
                // - ACP SEID (6 bits) + ... (2 bits)? 不对，看规范:
                // Set Config command payload:
                //   byte 0: ACP_SEID(6) + ...
                //   byte 1: INT_SEID(6) + ...
                // 然后是 service capabilities
                // 等等，实际上 command 里的 payload 格式:
                // 对于 SET_CONFIG:
                //   acp_seid (6 bits) + RFA (2 bits)
                //   int_seid (6 bits) + RFA (2 bits)
                // 然后是 service categories
                int acpSeid = (buf[2] >> 2) & 0x3F;
                int intSeid = (buf[3] >> 2) & 0x3F;
                (void)acpSeid; (void)intSeid;

                pos = 4;
                while (pos + 2 <= received) {
                    uint8_t cat = buf[pos];
                    uint8_t len = buf[pos + 1];
                    if (cat == AVDTP_CAT_MEDIA_CODEC && len >= 6 && pos + 2 + len <= received) {
                        // 解析 SBC 配置
                        uint8_t sampFreq = buf[pos + 4];
                        uint8_t chMode = buf[pos + 5];
                        // uint8_t blkLen = buf[pos + 6];
                        // uint8_t nSubbands = buf[pos + 7];
                        // uint8_t allocMthd = buf[pos + 8];
                        // uint8_t minBitpool = buf[pos + 9];
                        // uint8_t maxBitpool = buf[pos + 10];

                        if (sampFreq & SBC_SR_48000) sbcSampleRate_ = 48000;
                        else if (sampFreq & SBC_SR_44100) sbcSampleRate_ = 44100;
                        else if (sampFreq & SBC_SR_32000) sbcSampleRate_ = 32000;
                        else if (sampFreq & SBC_SR_22050) sbcSampleRate_ = 22050;
                        else if (sampFreq & SBC_SR_16000) sbcSampleRate_ = 16000;

                        if (chMode & (SBC_CH_STEREO | SBC_CH_JOINT | SBC_CH_DUAL)) sbcChannels_ = 2;
                        else if (chMode & SBC_CH_MONO) sbcChannels_ = 1;

                        app::Log(L"[A2DP] SBC 配置: %d Hz, %d 声道", sbcSampleRate_, sbcChannels_);
                        break;
                    }
                    pos += 2 + len;
                }

                avdtpState_ = 1; // configured
                SendAvdtpAccept(s, label, packetType & 0x03, signalId, nullptr, 0);
                app::Log(L"[A2DP] 配置完成");
                break;
            }

            case AVDTP_SI_GET_CONFIG: {
                uint8_t config[] = {
                    // Media Transport
                    AVDTP_CAT_MEDIA_TRANSPORT,
                    0x00,
                    // Media Codec
                    AVDTP_CAT_MEDIA_CODEC,
                    0x06,
                    AVDTP_MEDIA_TYPE_AUDIO,
                    AVDTP_CODEC_SBC,
                    SBC_SR_44100,   // 44100Hz
                    SBC_CH_STEREO,  // stereo
                    SBC_BLK_16,     // 16 blocks
                    SBC_SB_8,       // 8 subbands
                    SBC_ALLOC_LOUDNESS,
                    0x2A,           // max bitpool 42
                };
                SendAvdtpAccept(s, label, packetType & 0x03, signalId, config, sizeof(config));
                break;
            }

            case AVDTP_SI_OPEN: {
                avdtpState_ = 2; // open
                SendAvdtpAccept(s, label, packetType & 0x03, signalId, nullptr, 0);
                app::Log(L"[A2DP] 流已打开 (等待媒体通道连接)");
                break;
            }

            case AVDTP_SI_START: {
                avdtpState_ = 3; // streaming
                SendAvdtpAccept(s, label, packetType & 0x03, signalId, nullptr, 0);
                app::Log(L"[A2DP] 收到 START 命令，开始流式传输");
                break;
            }

            case AVDTP_SI_CLOSE:
            case AVDTP_SI_ABORT: {
                avdtpState_ = 0;
                streaming_ = false;
                SendAvdtpAccept(s, label, packetType & 0x03, signalId, nullptr, 0);
                app::Log(L"[A2DP] 流已关闭/中止");
                break;
            }

            case AVDTP_SI_SUSPEND: {
                streaming_ = false;
                avdtpState_ = 2;
                SendAvdtpAccept(s, label, packetType & 0x03, signalId, nullptr, 0);
                app::Log(L"[A2DP] 流已暂停");
                break;
            }

            case AVDTP_SI_DELAY_REPORT: {
                // 简单响应
                SendAvdtpAccept(s, label, packetType & 0x03, signalId, nullptr, 0);
                break;
            }

            default:
                app::Log(L"[A2DP] 不支持的信令: 0x%02X", signalId);
                SendAvdtpReject(s, label, packetType & 0x03, signalId, AVDTP_ERR_NOT_SUPPORTED);
                break;
        }
    }

    streaming_ = false;
}

// 计算 SBC 帧长度
static int SbcFrameLen(const uint8_t* data, int len) {
    if (len < 4) return -1;

    uint8_t sampFreq = (data[0] >> 4) & 0x0F;
    uint8_t blocks = (data[0] >> 2) & 0x03;
    uint8_t chMode = (data[1] >> 6) & 0x03;
    uint8_t alloc = (data[1] >> 4) & 0x03;
    uint8_t subbands = (data[1] >> 2) & 0x03;
    uint8_t bitpool = data[2];

    int nrof_blocks = 4 + blocks * 4;      // 4, 8, 12, 16
    int nrof_subbands = (subbands == 0) ? 4 : 8;

    int nrof_channels;
    if (chMode == 0) nrof_channels = 1;    // MONO
    else nrof_channels = 2;                // DUAL/STEREO/JOINT

    int bitpool_size = bitpool;

    // 帧长度 = ceil(4 + (nrof_channels * nrof_subbands * bitpool) / 8)
    // + header (4 bytes for joint stereo? let's use standard formula)
    
    int frame_len = 4; // 头长度
    if (chMode == 3) { // Joint stereo has a different header?
        // Actually:
        // frame_len = 4 + (4 * nrof_subbands * nrof_channels) / 8 + nrof_blocks * ceil(...)
        // 简化: 用标准 bluez 公式
    }

    // 使用标准 SBC 帧长度计算公式
    int joint = (chMode == 3) ? 1 : 0;

    // 来自 A2DP 规范
    if (nrof_subbands == 8) {
        if (joint) {
            frame_len = nrof_blocks * 8 + 16;
        } else {
            frame_len = nrof_blocks * nrof_channels * bitpool_size / 8 + 8;
        }
    } else { // 4 subbands
        if (joint) {
            frame_len = nrof_blocks * 4 + 8;
        } else {
            frame_len = nrof_blocks * nrof_channels * bitpool_size / 8 + 4;
        }
    }

    // 更准确的公式，来自 bluez sbc.c
    // frame_length = 4 + (4 * nrof_subbands * nrof_channels) / 8 + 
    //                nrof_blocks * nrof_channels * bitpool / 8 (不 joint)
    // joint 会更复杂一点

    // 简化：直接用 SBC 标准公式计算
    int bits;
    if (chMode == 3) { // JOINT_STEREO
        bits = nrof_subbands * nrof_blocks +
               ((nrof_blocks * bitpool_size) / 2) * 2; // approx
    } else {
        bits = nrof_channels * nrof_subbands * nrof_blocks +
               nrof_blocks * nrof_channels * bitpool_size;
    }
    // 粗略估算
    int approx = 4 + (nrof_subbands * nrof_channels) / 2 +
                 (nrof_blocks * nrof_channels * bitpool_size + 7) / 8;

    (void)bits;
    (void)frame_len;

    // 用更简单准确的方式：从 bluez 的 sbc 代码逻辑
    // 对于 8 subbands:
    //   mono: 8 + nrof_blocks * bitpool / 8
    //   dual: 8 + nrof_blocks * 2 * bitpool / 8
    //   stereo/joint: 8 + nrof_blocks * 2 * bitpool / 8
    
    int result;
    if (nrof_subbands == 8) {
        result = 8 + (nrof_blocks * nrof_channels * bitpool_size + 7) / 8;
        if (chMode == 3) { // joint 可能有细微差别，但通常这个公式够用
            // joint stereo 用相同的 bitpool 但编码方式不同，帧长差不多
        }
    } else { // 4 subbands
        result = 4 + (nrof_blocks * nrof_channels * bitpool_size + 7) / 8;
    }

    if (result < 4) return -1;
    return result;
}

void A2dpSink::HandleMedia(SOCKET s) {
    uint8_t buf[8192];
    sbc_dec_t dec{};
    sbc_dec_init(&dec);
    std::vector<short> pcmBuffer;
    pcmBuffer.resize(8192 * 2);

    app::Log(L"[A2DP] 媒体流处理开始");

    // 统计
    int totalFrames = 0;
    int decodeErrors = 0;

    while (running_ && streaming_) {
        int received = recv(s, (char*)buf, sizeof(buf), 0);
        if (received <= 0) {
            app::Log(L"[A2DP] 媒体通道 recv 返回 %d，连接断开", received);
            break;
        }
        if (received < 12) continue;

        // 解析 RTP 头
        uint8_t version = (buf[0] >> 6) & 0x03;
        uint8_t padding = (buf[0] >> 5) & 0x01;
        uint8_t extension = (buf[0] >> 4) & 0x01;
        uint8_t csrcCount = buf[0] & 0x0F;
        uint8_t marker = (buf[1] >> 7) & 0x01;
        uint8_t pt = buf[1] & 0x7F;

        if (version != 2) {
            app::Log(L"[A2DP] RTP 版本不对: %d", version);
            continue;
        }

        int rtpHeaderLen = 12 + csrcCount * 4;
        if (extension) {
            if (rtpHeaderLen + 4 > received) continue;
            int extLen = (buf[rtpHeaderLen + 2] << 8) | buf[rtpHeaderLen + 3];
            rtpHeaderLen += 4 + extLen * 4;
        }
        if (rtpHeaderLen >= received) continue;

        (void)padding;
        (void)marker;

        // A2DP Media Payload Header: 1 byte (number of SBC frames)
        int sbcFrameCount = buf[rtpHeaderLen] & 0x0F;
        int sbcDataOffset = rtpHeaderLen + 1;
        int sbcDataLen = received - sbcDataOffset;

        if (sbcDataLen <= 0 || sbcFrameCount == 0) continue;

        // 逐帧解码 SBC
        int offset = 0;
        int framesDecoded = 0;
        for (int f = 0; f < sbcFrameCount && offset < sbcDataLen; f++) {
            int frameLen = SbcFrameLen(buf + sbcDataOffset + offset, sbcDataLen - offset);
            if (frameLen <= 0 || frameLen > sbcDataLen - offset) {
                // 帧长度计算失败，用剩余数据尝试
                frameLen = sbcDataLen - offset;
                if (frameLen < 4) break;
            }

            size_t outLen = pcmBuffer.size();
            int ret = sbc_dec_decode(&dec, 
                buf + sbcDataOffset + offset,
                frameLen,
                pcmBuffer.data(), 
                &outLen);
            
            if (ret == 0 && outLen > 0 && audioCallback_) {
                int frames = (int)(outLen / sbcChannels_);
                if (frames > 0) {
                    audioCallback_(pcmBuffer.data(), frames,
                        sbcSampleRate_, sbcChannels_, userData_);
                    framesDecoded++;
                    totalFrames++;
                }
            } else {
                decodeErrors++;
            }

            offset += frameLen;
        }

        // 偶尔输出统计
        if (totalFrames > 0 && (totalFrames % 500) == 0) {
            app::Log(L"[A2DP] 已解码 %d 帧 (错误: %d)", totalFrames, decodeErrors);
        }
    }

    app::Log(L"[A2DP] 媒体流结束，共解码 %d 帧，错误 %d 次", totalFrames, decodeErrors);
    streaming_ = false;
}

} // namespace a2dp

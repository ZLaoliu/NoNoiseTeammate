#include "app.h"
#include <cstdarg>
#include <cstdio>
#include <mutex>

namespace app {

// 日志回调（线程安全）
static std::mutex g_logMutex;
static LogCallback g_logCallback;

void SetLogCallback(LogCallback cb) {
    std::lock_guard<std::mutex> lk(g_logMutex);
    g_logCallback = std::move(cb);
}

std::wstring AddressToString(uint64_t addr) {
    wchar_t buf[24];
    swprintf(buf, 24, L"%02X:%02X:%02X:%02X:%02X:%02X",
        (unsigned)((addr >> 40) & 0xFF),
        (unsigned)((addr >> 32) & 0xFF),
        (unsigned)((addr >> 24) & 0xFF),
        (unsigned)((addr >> 16) & 0xFF),
        (unsigned)((addr >> 8) & 0xFF),
        (unsigned)(addr & 0xFF));
    return buf;
}

uint64_t StringToAddress(const std::wstring& s) {
    uint64_t a = 0;
    unsigned b[6] = {0};
    if (swscanf(s.c_str(), L"%02X:%02X:%02X:%02X:%02X:%02X",
        &b[5], &b[4], &b[3], &b[2], &b[1], &b[0]) == 6) {
        a = ((uint64_t)b[5] << 40) | ((uint64_t)b[4] << 32) |
            ((uint64_t)b[3] << 24) | ((uint64_t)b[2] << 16) |
            ((uint64_t)b[1] << 8) | (uint64_t)b[0];
    }
    return a;
}

void Log(const wchar_t* fmt, ...) {
    wchar_t buf[1024];
    va_list args;
    va_start(args, fmt);
    int n = vswprintf(buf, 1024, fmt, args);
    va_end(args);
    if (n > 0) {
        OutputDebugStringW(buf);
        OutputDebugStringW(L"\n");
        // 转发给 GUI（线程安全）
        LogCallback cb;
        {
            std::lock_guard<std::mutex> lk(g_logMutex);
            cb = g_logCallback;
        }
        if (cb) cb(buf);
    }
}

} // namespace app

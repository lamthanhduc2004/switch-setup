#include "clock.hpp"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <switch.h>

// Chỉ time:s mới được đặt đồng hồ; mặc định của libnx là time:u.
extern "C" TimeServiceType __nx_time_service_type;
TimeServiceType __nx_time_service_type = TimeServiceType_System;

constexpr u64 NtpEpoch = 2208988800ull; // 1900 -> 1970
constexpr u64 MinTime = 1767225600ull;  // 2026-01-01: giờ cũ hơn chắc chắn là sai

static u64 queryNtp(const char *host) {
    addrinfo hints = {}, *res = nullptr;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, "123", &hints, &res) != 0 || !res) return 0;
    u64 result = 0;
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd >= 0) {
        timeval tv = {3, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        u8 p[48] = {0x23}; // NTPv4, client
        if (connect(fd, res->ai_addr, res->ai_addrlen) == 0 && send(fd, p, sizeof(p), 0) == sizeof(p) &&
            recv(fd, p, sizeof(p), 0) == sizeof(p) && (p[0] & 7) == 4 && p[1] >= 1 && p[1] <= 15) {
            const u64 secs = ((u64)p[40] << 24) | (p[41] << 16) | (p[42] << 8) | p[43];
            if (secs > NtpEpoch && secs - NtpEpoch >= MinTime) result = secs - NtpEpoch;
        }
        close(fd);
    }
    freeaddrinfo(res);
    return result;
}

bool clockSync(std::string &message) {
    Result rc = socketInitializeDefault();
    if (R_FAILED(rc)) return message = "khong mo duoc mang", false;
    u64 now = 0;
    for (const char *h : {"pool.ntp.org", "time.google.com", "time.cloudflare.com"})
        if (!now) now = queryNtp(h);
    socketExit();
    if (!now) return message = "may chu gio khong tra loi", false;

    rc = timeSetCurrentTime(TimeType_NetworkSystemClock, now);
    bool automatic = false;
    setsysIsUserSystemClockAutomaticCorrectionEnabled(&automatic);
    // Đang tự đồng bộ thì giờ người dùng đi theo đồng hồ mạng, không đặt riêng được.
    if (R_SUCCEEDED(rc) && !automatic) {
        rc = timeSetCurrentTime(TimeType_UserSystemClock, now);
        if (R_SUCCEEDED(rc)) rc = setsysSetUserSystemClockAutomaticCorrectionEnabled(true);
    }
    u64 check = 0;
    if (R_SUCCEEDED(rc)) rc = timeGetCurrentTime(TimeType_UserSystemClock, &check);
    char s[64];
    if (R_FAILED(rc)) {
        snprintf(s, sizeof(s), "khong dat duoc gio (0x%x)", rc);
        return message = s, false;
    }
    if (check + 10 < now || check > now + 10) return message = "may van giu gio cu", false;
    const time_t t = check;
    strftime(s, sizeof(s), "%d/%m/%Y %H:%M UTC", gmtime(&t));
    message = s;
    return true;
}

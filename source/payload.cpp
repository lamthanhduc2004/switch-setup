// Erista: nạp payload qua Atmosphère (bpc:ams). Mariko không làm được vậy, nên báo hekate mở mục đầu tiên
// trong bootloader/ini qua thanh ghi RTC (hekate: bdk/rtc/max77620-rtc.c, _r2c_get_config_t210b01).
#include "payload.hpp"
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <vector>

// "!" để file đứng đầu danh sách (hekate xếp theo ASCII), tức là mục số 1.
constexpr const char *IniPath = "sdmc:/bootloader/ini/!lockpick_rcm.ini";
constexpr size_t MaxPayload = 0x24000;

static std::vector<u8> g_payload; // Chỉ dùng trên Erista
static bool g_mariko;

static bool readFile(const char *path, std::vector<u8> &out, size_t max) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    out.resize(max + 1);
    const size_t n = fread(out.data(), 1, out.size(), f);
    const bool ok = !ferror(f) && n > 0 && n <= max;
    fclose(f);
    out.resize(n);
    return ok;
}

bool payloadPrepare(const std::string &path, std::string &error) {
    std::vector<u8> payload;
    if (!readFile(("sdmc:" + path).c_str(), payload, MaxPayload)) return error = "khong doc duoc " + path, false;
    SetSysProductModel model = SetSysProductModel_Invalid;
    if (R_FAILED(setsysGetProductModel(&model)) || model == SetSysProductModel_Invalid)
        return error = "khong nhan ra doi may", false;
    g_mariko = model != SetSysProductModel_Nx && model != SetSysProductModel_Copper;
    if (!g_mariko) {
        g_payload = std::move(payload);
        g_payload.resize(MaxPayload);
        return true;
    }

    // Chỉ hekate hiểu yêu cầu qua RTC.
    std::vector<u8> boot;
    if (!readFile("sdmc:/payload.bin", boot, 0x30000) || boot.size() < 0x11c || memcmp(boot.data() + 0x118, "ICTC", 4) != 0)
        return error = "/payload.bin khong phai hekate", false;
    mkdir("sdmc:/bootloader/ini", 0777);
    FILE *f = fopen(IniPath, "w");
    if (!f) return error = "khong ghi duoc bootloader/ini", false;
    const bool ok = fprintf(f, "[Lockpick_RCM]\npayload=%s\nbootwait=0\n", path.c_str() + (path[0] == '/')) > 0;
    if (fclose(f) != 0 || !ok) return error = "khong ghi duoc bootloader/ini", false;
    return true;
}

static Result rtcWrite(I2cSession *s, u8 reg, u8 value) {
    const u8 cmd[2] = {reg, value};
    return i2csessionSendAuto(s, cmd, sizeof(cmd), I2cTransactionOption_All);
}

static Result rtcRead(I2cSession *s, u8 reg, u8 *value) {
    const Result rc = i2csessionSendAuto(s, &reg, 1, I2cTransactionOption_All);
    return R_FAILED(rc) ? rc : i2csessionReceiveAuto(s, value, 1, I2cTransactionOption_All);
}

static Result armHekate() {
    constexpr u8 Update = 0x04, Alarm1 = 0x0e, Magic = 0x77;
    // reason = SELF (1) | mục 1 << 4 | danh sách bootloader/ini (1 << 8), chia thành hai phần 6 bit.
    constexpr u16 Reason = 1 | (1 << 4) | (1 << 8);
    Result rc = i2cInitialize();
    if (R_FAILED(rc)) return rc;
    I2cSession s;
    rc = i2cOpenSession(&s, I2cDevice_Max77620Rtc);
    if (R_SUCCEEDED(rc)) {
        const auto write = [&](u8 reg, u8 v) { if (R_SUCCEEDED(rc)) rc = rtcWrite(&s, reg, v); };
        write(Update, 0x10); // Đọc đồng hồ vào thanh ghi
        svcSleepThread(16'000'000);
        for (u8 i = 0; i < 14 && R_SUCCEEDED(rc); i++) { // Tắt báo thức 1 và 2
            u8 v = 0;
            rc = rtcRead(&s, Alarm1 + i, &v);
            write(Alarm1 + i, v & 0x7f);
        }
        write(0x13, Reason & 0x3f);
        write(0x1a, Reason >> 6);
        write(0x11, Magic);
        write(0x18, Magic);
        write(Update, 0x01);
        svcSleepThread(16'000'000);
        i2csessionClose(&s);
    }
    i2cExit();
    return rc;
}

static Result armAtmosphere() {
    Handle h;
    Result rc = svcConnectToNamedPort(&h, "bpc:ams");
    if (R_FAILED(rc)) return rc;
    Service s;
    serviceCreate(&s, h);
    rc = serviceDispatch(&s, 65001, // SetRebootPayload
        .buffer_attrs = {SfBufferAttr_In | SfBufferAttr_HipcMapAlias},
        .buffers = {{g_payload.data(), g_payload.size()}});
    serviceClose(&s);
    return rc;
}

Result payloadArm() {
    return g_mariko ? armHekate() : armAtmosphere();
}

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <switch.h>
#include "account.hpp"
#include "clock.hpp"
#include "firmware.hpp"
#include "nsp.hpp"
#include "payload.hpp"
#include "forwarder.hpp"
#include "ini.hpp"
#include "settings.hpp"
#include "wifi.hpp"

#define DIR_ "sdmc:/config/switch-setup"
static const char *const ConfigPath = DIR_ "/config.ini";
static const char *const WifiPath = DIR_ "/wifi.ini";
static const char *const LogPath = DIR_ "/log.txt";

#define GREEN "\x1b[32m"
#define RED "\x1b[31m"
#define YELLOW "\x1b[33m"
#define CYAN "\x1b[36m"
#define RESET "\x1b[0m"

static PadState g_pad;
static Ini g_config, g_wifi;
static std::string g_serial; // Chỉ dùng để đặt tên file backup theo máy
static bool g_emummc, g_emummcKnown, g_nifm;
static int g_failed;

static bool exists(const std::string &path) {
    struct stat st;
    return stat(("sdmc:" + path).c_str(), &st) == 0;
}

static u64 waitKeys(u64 mask) {
    consoleUpdate(nullptr);
    while (appletMainLoop()) {
        padUpdate(&g_pad);
        const u64 k = padGetButtonsDown(&g_pad) & mask;
        if (k) return k;
        svcSleepThread(16'000'000);
    }
    return HidNpadButton_Plus;
}

// Trả về true nếu hết giờ, false nếu người dùng bấm B.
static bool countdown(const char *what, int seconds) {
    for (int i = seconds; i > 0; i--) {
        printf("\r  " YELLOW "%s sau %d giay. Giu B de dung." RESET " ", what, i);
        consoleUpdate(nullptr);
        for (int t = 0; t < 60; t++) {
            padUpdate(&g_pad);
            if (padGetButtons(&g_pad) & HidNpadButton_B) {
                printf("\n");
                return false;
            }
            svcSleepThread(16'666'666);
        }
    }
    printf("\n");
    return true;
}

enum class St { Ok, Skip, Fail };

// Một dòng kết quả: in ra màn hình và ghi vào log.txt. Không ghi mật khẩu hay tên Wi-Fi.
static void report(St st, const char *fmt, ...) {
    char s[256];
    va_list va;
    va_start(va, fmt);
    vsnprintf(s, sizeof(s), fmt, va);
    va_end(va);
    const char *tag = st == St::Ok ? "[OK]  " : st == St::Skip ? "[--]  " : "[LOI] ";
    printf("\r  %s%s" RESET "%-66s\n", st == St::Ok ? GREEN : st == St::Skip ? CYAN : RED, tag, s);
    consoleUpdate(nullptr);
    if (st == St::Fail) g_failed++;
    if (FILE *f = fopen(LogPath, "a")) {
        fprintf(f, "%s%s\n", tag, s);
        fclose(f);
    }
}

static void reportRc(const char *label, Result rc) {
    if (R_SUCCEEDED(rc)) report(St::Ok, "%s", label);
    else report(St::Fail, "%s (0x%x: %04u-%04u)", label, rc, 2000 + R_MODULE(rc), R_DESCRIPTION(rc));
}

static void progress(const char *stage, int percent) {
    if (percent < 0) printf("\r  ...   %-66s", stage);
    else printf("\r  %3d%%  %-66s", percent, stage);
    consoleUpdate(nullptr);
}

// sysMMC và emuMMC có cài đặt riêng, nên backup cũng tách riêng.
static std::string backupPath() {
    return std::string(DIR_ "/backup-") + g_serial + (g_emummc ? "-emu.ini" : "-sys.ini");
}

static void detect() {
    u64 v = 0;
    if (R_SUCCEEDED(splInitialize())) {
        g_emummcKnown = R_SUCCEEDED(splGetConfig(static_cast<SplConfigItem>(65007), &v)); // ExosphereEmummcType
        g_emummc = g_emummcKnown && v != 0;
        splExit();
    }
    SetSysSerialNumber sn = {};
    if (R_SUCCEEDED(setsysGetSerialNumber(&sn))) g_serial.assign(sn.number, strnlen(sn.number, sizeof(sn.number)));
    if (g_serial.empty()) g_serial = "unknown";
}

static void header() {
    consoleClear();
    SetSysFirmwareVersion fw = {};
    setsysGetFirmwareVersion(&fw);
    printf("\n  " CYAN "SWITCH SETUP 0.6.1" RESET "   FW %s   Dang chay: %s%s" RESET "\n\n", fw.display_version,
           g_emummc ? GREEN : YELLOW, !g_emummcKnown ? "khong ro" : g_emummc ? "emuMMC" : "sysMMC (NAND that)");
}

static void stepSettings() {
    // Giữ bản gốc đầu tiên: chạy lại không được ghi đè giá trị ban đầu của máy.
    Ini backup;
    if (!iniLoad(backupPath().c_str(), backup)) {
        for (const auto &s : settingsAll()) {
            std::string cur;
            if (R_SUCCEEDED(s.get(cur))) backup[s.key] = cur;
        }
        if (!iniSave(backupPath().c_str(), backup)) return report(St::Fail, "Khong ghi duoc backup, bo qua phan cai dat");
    }
    for (const auto &s : settingsAll()) {
        const std::string want = iniGet(g_config, s.key);
        std::string now;
        Result rc = s.get(now);
        if (want.empty()) {
            report(St::Skip, "%s: khong doi (hien tai: %s)", s.label, R_SUCCEEDED(rc) ? now.c_str() : "?");
            continue;
        }
        if (R_SUCCEEDED(rc) && now == want) {
            report(St::Ok, "%s: %s (da dung san)", s.label, want.c_str());
            continue;
        }
        rc = s.set(want);
        if (R_SUCCEEDED(rc)) rc = s.get(now);
        if (R_SUCCEEDED(rc) && now == want) report(St::Ok, "%s: %s", s.label, want.c_str());
        else if (R_SUCCEEDED(rc)) report(St::Fail, "%s: may van giu %s", s.label, now.c_str());
        else reportRc(s.label, rc);
    }
}

static NifmRequest g_request;
static bool g_requested;

// Giữ yêu cầu mạng mở để bước đồng bộ giờ dùng tiếp; đóng bằng releaseNetwork().
static bool connectNetwork() {
    if (!g_nifm || R_FAILED(nifmCreateRequest(&g_request, true))) return false;
    g_requested = true;
    nifmRequestSubmit(&g_request);
    for (int i = 0; i < 200; i++) {
        u32 ip = 0;
        if (R_SUCCEEDED(nifmGetCurrentIpAddress(&ip)) && ip) return true;
        svcSleepThread(100'000'000);
    }
    return false;
}

static void releaseNetwork() {
    if (g_requested) nifmRequestClose(&g_request);
    g_requested = false;
}

static bool stepWifi() {
    // Có CFW mà chưa chặn máy chủ Nintendo thì không tự nối mạng.
    if (!exists("/atmosphere/hosts/default.txt") && !exists("/atmosphere/hosts/emummc.txt"))
        return report(St::Fail, "Wi-Fi: chua co file chan Nintendo trong /atmosphere/hosts, khong noi"), false;
    const std::string ssid = iniGet(g_wifi, "ssid");
    if (ssid.empty()) return report(St::Skip, "Wi-Fi: khong co wifi.ini"), connectNetwork();
    if (ssid == "TEN_WIFI") return report(St::Fail, "Wi-Fi: chua dien ten mang trong wifi.ini"), false;
    if (!g_nifm) return report(St::Fail, "Wi-Fi: khong mo duoc dich vu mang"), false;
    progress("Wi-Fi: dang luu va ket noi", -1);
    Result rc = wifiSave(ssid, iniGet(g_wifi, "password"), iniGet(g_wifi, "hidden") == "1");
    if (R_SUCCEEDED(rc)) rc = nifmSetWirelessCommunicationEnabled(true);
    if (R_FAILED(rc)) return reportRc("Wi-Fi", rc), false;
    const bool ok = connectNetwork();
    report(ok ? St::Ok : St::Fail, ok ? "Wi-Fi: da ket noi" : "Wi-Fi: da luu nhung khong noi duoc, kiem tra ten/mat khau");
    return ok;
}

static void stepClock(bool online) {
    if (iniGet(g_config, "sync_time") != "1") return report(St::Skip, "Dong bo gio: bo qua");
    if (!online) return report(St::Fail, "Dong bo gio: khong co mang");
    progress("Dang dong bo gio", -1);
    std::string msg;
    const bool ok = clockSync(msg);
    report(ok ? St::Ok : St::Fail, "Dong bo gio: %s", msg.c_str());
}

static void stepForwarder() {
    const std::string nro = iniGet(g_config, "forwarder");
    if (nro.empty()) return report(St::Skip, "Forwarder: bo qua");
    if (!exists(nro)) return report(St::Fail, "Forwarder: khong thay %s", nro.c_str());
    progress("Dang cai forwarder", -1);
    const std::string name = iniGet(g_config, "forwarder_name", "RetroArch");
    reportRc(("Forwarder: " + name).c_str(), forwarderInstall("sdmc:" + nro, name));
}

static void stepTinfoil() {
    if (iniGet(g_config, "tinfoil") != "1") return report(St::Skip, "Tinfoil: bo qua");
    constexpr u64 Tid = 0x050000BADDAD0000;
    const std::string nsp = nspFind(Tid);
    if (nsp.empty()) return report(St::Fail, "Tinfoil: khong thay file [050000BADDAD0000]...nsp o goc the");
    std::string msg;
    const NspStatus st = nspInstall(nsp, Tid, msg, progress);
    report(st == NspStatus::Failed ? St::Fail : St::Ok, "Tinfoil: %s", msg.c_str());
}

static void stepUser() {
    const std::string name = iniGet(g_config, "user_name");
    if (name.empty()) return report(St::Skip, "Tao user: bo qua");
    bool created = false;
    const Result rc = accountEnsureUser(name, created);
    if (R_FAILED(rc)) reportRc("Tao user", rc);
    else if (created) report(St::Ok, "Tao user: %s", name.c_str());
    else report(St::Ok, "User: may da co san");
}

// Chọn trước khi chạy để phần còn lại không cần người ngồi chờ. skip != nullptr: không cập nhật, kèm lý do.
static std::string chooseFirmware(const char *&skip, bool &error) {
    skip = nullptr;
    error = false;
    const std::string cfg = iniGet(g_config, "firmware");
    if (cfg.empty()) return skip = "bo qua", "";
    if (!g_emummc && iniGet(g_config, "firmware_on_sysmmc") != "1") return skip = "dang o sysMMC nen khong cap nhat", "";
    if (cfg != "auto") return cfg;
    printf("  Dang tim firmware tren the...\n");
    consoleUpdate(nullptr);
    const std::vector<Firmware> list = firmwareFind();
    if (list.empty()) return skip = "khong thay thu muc firmware hop le tren the", error = true, "";
    if (list.size() == 1) return list[0].dir;

    SetSysFirmwareVersion cur = {};
    setsysGetFirmwareVersion(&cur);
    const u32 now = MAKEHOSVERSION(cur.major, cur.minor, cur.micro);
    const int count = std::min<int>(list.size(), 30) + 1; // Dòng cuối: không cập nhật
    int cursor = 0;
    while (true) {
        header();
        printf("  Co %d ban firmware. Len/Xuong: chon   A: dong y\n\n", (int)list.size());
        for (int i = 0; i < count; i++) {
            const char *mark = i == cursor ? CYAN ">" : " ";
            if (i == count - 1) {
                printf("  %s Khong cap nhat" RESET "\n", mark);
                continue;
            }
            const u32 v = list[i].version;
            printf("  %s %u.%u.%u   %.44s%s" RESET "\n", mark, HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v), list[i].dir.c_str(),
                   v == now ? "  (dang dung)" : v < now ? "  (cu hon, khong ha cap)" : "");
        }
        const u64 k = waitKeys(HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_A);
        if (k & HidNpadButton_AnyUp) cursor = (cursor + count - 1) % count;
        else if (k & HidNpadButton_AnyDown) cursor = (cursor + 1) % count;
        else if (k & HidNpadButton_A) break;
        else return skip = "khong chon", ""; // App đang bị đóng
    }
    if (cursor == count - 1) return skip = "ban chon khong cap nhat", "";
    return list[cursor].dir;
}

static bool stepFirmware(const std::string &dir, const char *skip, bool error) {
    if (skip) return report(error ? St::Fail : St::Skip, "Firmware: %s", skip), false;
    if (!exists(dir)) return report(St::Fail, "Firmware: khong thay %s", dir.c_str()), false;
    u32 charge = 0;
    PsmChargerType charger = PsmChargerType_Unconnected;
    if (R_SUCCEEDED(psmInitialize())) {
        psmGetBatteryChargePercentage(&charge);
        psmGetChargerType(&charger);
        psmExit();
    }
    if (charge < 30 && charger == PsmChargerType_Unconnected)
        return report(St::Fail, "Firmware: pin %u%%, hay cam sac roi chay lai", charge), false;
    std::string msg;
    const FwStatus s = firmwareUpdate(dir, msg, progress);
    report(s == FwStatus::Failed ? St::Fail : St::Ok, "Firmware: %s", msg.c_str());
    return s == FwStatus::Applied;
}

static void stepLink() {
    if (iniGet(g_config, "link_accounts") != "1") return report(St::Skip, "Lien ket tai khoan: bo qua");
    progress("Dang lien ket tai khoan", -1);
    int n = 0;
    const Result rc = accountLinkAll(iniGet(g_config, "link_country", "US"), n);
    if (R_FAILED(rc)) return reportRc("Lien ket tai khoan", rc);
    if (n) report(St::Ok, "Lien ket tai khoan: %d user", n);
    else report(St::Ok, "Lien ket tai khoan: da lien ket san");
}

static void reboot(bool lockpick) {
    if (lockpick)
        printf("\n  " YELLOW "May se mo Lockpick_RCM. Bam VOL- mot lan toi \"Dump from EmuNAND\", bam POWER." RESET
               "\n  Xong thi chon \"Reboot to hekate\".\n");
    printf("\n  Dang khoi dong lai...\n");
    consoleUpdate(nullptr);
    fsdevCommitDevice("sdmc");
    svcSleepThread(lockpick ? 7'000'000'000 : 3'000'000'000); // Cài đặt được ghi xuống NAND trễ
    if (lockpick) {
        const Result rc = payloadArm();
        if (R_FAILED(rc)) reportRc("Mo Lockpick", rc); // Vẫn khởi động lại bình thường
    }
    // Atmosphere bắt lệnh bpc của homebrew, nên máy quay lại CFW theo power_menu_reboot_function.
    if (R_SUCCEEDED(bpcInitialize())) {
        bpcRebootSystem();
        bpcExit();
    }
    svcSleepThread(5'000'000'000);
    printf("  " RED "Khong tu khoi dong lai duoc. Giu nut nguon de khoi dong lai." RESET "\n");
    consoleUpdate(nullptr);
    while (true) svcSleepThread(1'000'000'000);
}

// Chuẩn bị mở Lockpick_RCM ở lần khởi động lại này. Firmware mới có khoá mới nên phải dump lại.
static bool stepLockpick(bool firmwareUpdated) {
    if (iniGet(g_config, "lockpick") != "1") return report(St::Skip, "Lockpick: bo qua"), false;
    if (!g_emummc) return report(St::Skip, "Lockpick: dang o sysMMC nen bo qua"), false;
    if (!firmwareUpdated && exists("/switch/prod.keys")) return report(St::Ok, "Lockpick: da co /switch/prod.keys"), false;
    std::string error;
    if (!payloadPrepare("/bootloader/payloads/Lockpick_RCM.bin", error)) return report(St::Fail, "Lockpick: %s", error.c_str()), false;
    report(St::Ok, "Lockpick: se mo sau khi khoi dong lai");
    return true;
}

static void runAll() {
    header();
    const char *fwSkip;
    bool fwError;
    const std::string fwDir = chooseFirmware(fwSkip, fwError);
    header();
    remove(LogPath);
    g_failed = 0;
    appletSetAutoSleepDisabled(true);
    if (R_SUCCEEDED(hiddbgInitialize())) { // Nút Home giữa lúc ghi firmware có thể làm hỏng cập nhật
        hiddbgDeactivateHomeButton();
        hiddbgExit();
    }
    stepSettings();
    stepClock(stepWifi());
    releaseNetwork();
    stepForwarder();
    stepTinfoil();
    stepUser();
    const bool fw = stepFirmware(fwDir, fwSkip, fwError);
    const bool lockpick = stepLockpick(fw);
    appletSetAutoSleepDisabled(false);

    // Mọi lần chờ người dùng phải nằm trước stepLink(): bước đó dừng dịch vụ account, và nim sẽ làm
    // sập máy (2011-0301) nếu không khởi động lại ngay sau đó.
    if (g_failed) {
        printf("\n  " RED "%d muc loi, xem o tren (da luu vao log.txt)." RESET "\n  A = lien ket tai khoan + khoi dong lai%s\n\n",
               g_failed, fw ? " (bat buoc)" : "   + = thoat");
        consoleUpdate(nullptr);
        const u64 k = waitKeys(HidNpadButton_A | (fw ? 0 : HidNpadButton_Plus));
        if (k & HidNpadButton_Plus && !fw) return;
    }
    const int before = g_failed;
    stepLink();
    if (!g_failed) printf("\n  " GREEN "XONG TAT CA." RESET "\n");
    else if (g_failed > before) printf("\n  " RED "Lien ket tai khoan loi, xem log.txt sau khi khoi dong lai." RESET "\n");
    reboot(lockpick);
}

static void undo() {
    header();
    Ini b;
    if (!iniLoad(backupPath().c_str(), b)) {
        printf("  Chua co backup cho may nay.\n");
    } else {
        for (const auto &s : settingsAll()) {
            const std::string v = iniGet(b, s.key);
            // Mục app không đụng tới thì không ghi lại.
            if (!v.empty() && !iniGet(g_config, s.key).empty()) reportRc(s.label, s.set(v));
        }
        printf("\n  Da tra cai dat ve ban dau. Khong gom Wi-Fi, tai khoan, forwarder, firmware.\n");
    }
    printf("  B = quay lai\n");
    waitKeys(HidNpadButton_B);
}

static void cleanup() {
    header();
    const std::string ssid = iniGet(g_wifi, "ssid");
    if (ssid.empty()) {
        printf("  Khong co wifi.ini, khong can don.\n");
    } else {
        const Result rc = g_nifm ? wifiRemove(ssid) : MAKERESULT(Module_Libnx, LibnxError_NotInitialized);
        reportRc("Xoa Wi-Fi cua tiem khoi may", rc);
        // Chưa xoá được thì giữ wifi.ini, vì cần tên mạng để thử lại.
        if (R_SUCCEEDED(rc)) {
            const bool gone = remove(WifiPath) == 0;
            report(gone ? St::Ok : St::Fail, "Xoa wifi.ini (co mat khau) khoi the");
            if (gone) g_wifi.clear();
        }
    }
    printf("\n  B = quay lai\n");
    waitKeys(HidNpadButton_B);
}

int main(int, char **) {
    consoleInit(nullptr);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&g_pad);
    mkdir("sdmc:/config", 0777);
    mkdir(DIR_, 0777);

    if (R_FAILED(setsysInitialize())) {
        printf("\n  Khong mo duoc dich vu set:sys.   + = thoat\n");
        waitKeys(HidNpadButton_Plus);
        consoleExit(nullptr);
        return 1;
    }
    g_nifm = R_SUCCEEDED(nifmInitialize(NifmServiceType_Admin));
    detect();
    const bool hasConfig = iniLoad(ConfigPath, g_config);
    iniLoad(WifiPath, g_wifi);

    // Đã setup máy này rồi (có backup) thì mở app không tự chạy lại.
    struct stat st;
    bool autoRun = hasConfig && g_emummc && iniGet(g_config, "auto_start") == "1" && stat(backupPath().c_str(), &st) != 0;
    while (true) {
        header();
        if (!hasConfig) printf("  " RED "Khong thay %s" RESET "\n", ConfigPath);
        else printf("  " GREEN "A = SETUP TAT CA" RESET "\n");
        printf("  X = don dep Wi-Fi truoc khi giao may\n  Y = hoan tac cai dat\n  + = thoat\n\n");
        if (autoRun) {
            autoRun = false;
            if (countdown("Tu chay setup", 5)) {
                runAll();
                continue;
            }
        }
        const u64 k = waitKeys((hasConfig ? HidNpadButton_A : 0) | HidNpadButton_X | HidNpadButton_Y | HidNpadButton_Plus);
        if (k & HidNpadButton_Plus) break;
        if (k & HidNpadButton_A) runAll();
        else if (k & HidNpadButton_X) cleanup();
        else if (k & HidNpadButton_Y) undo();
    }

    if (g_nifm) nifmExit();
    setsysExit();
    consoleExit(nullptr);
    return 0;
}

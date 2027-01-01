#include "settings.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>

static Result parseBool(const std::string &s, bool &out) {
    if (s != "0" && s != "1") return BadValue;
    out = s == "1";
    return 0;
}

template <Result (*Get)(bool *)>
static Result getBool(std::string &out) {
    bool v = false;
    const Result rc = Get(&v);
    if (R_SUCCEEDED(rc)) out = v ? "1" : "0";
    return rc;
}

template <Result (*Set)(bool)>
static Result setBool(const std::string &in) {
    bool v;
    const Result rc = parseBool(in, v);
    return R_FAILED(rc) ? rc : Set(v);
}

static Result getTheme(std::string &out) {
    ColorSetId id;
    const Result rc = setsysGetColorSetId(&id);
    if (R_SUCCEEDED(rc)) out = id == ColorSetId_Dark ? "dark" : "light";
    return rc;
}

static Result setTheme(const std::string &in) {
    if (in != "dark" && in != "light") return BadValue;
    return setsysSetColorSetId(in == "dark" ? ColorSetId_Dark : ColorSetId_Light);
}

static Result getTimezone(std::string &out) {
    TimeLocationName n = {};
    const Result rc = setsysGetDeviceTimeZoneLocationName(&n);
    if (R_SUCCEEDED(rc)) out.assign(n.name, strnlen(n.name, sizeof(n.name)));
    return rc;
}

// App mở time:s để đặt đồng hồ, nhưng time:s không hỗ trợ LoadTimeZoneRule (2116-0990), nên hỏi riêng time:u.
static Result checkTimezone(const TimeLocationName &name) {
    TimeZoneRule *rule = static_cast<TimeZoneRule *>(malloc(sizeof(TimeZoneRule)));
    if (!rule) return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    Service time, zone;
    Result rc = smGetService(&time, "time:u");
    if (R_SUCCEEDED(rc)) {
        rc = serviceDispatch(&time, 3, .out_num_objects = 1, .out_objects = &zone); // GetTimeZoneService
        if (R_SUCCEEDED(rc)) {
            rc = serviceDispatchIn(&zone, 4, name, // LoadTimeZoneRule
                .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                .buffers = {{rule, sizeof(*rule)}});
            serviceClose(&zone);
        }
        serviceClose(&time);
    }
    free(rule);
    return rc;
}

static Result setTimezone(const std::string &in) {
    TimeLocationName n = {};
    if (in.empty() || in.size() >= sizeof(n.name)) return BadValue;
    memcpy(n.name, in.data(), in.size());
    // Tên sai (gõ nhầm) không được ghi vào máy.
    const Result rc = checkTimezone(n);
    return R_FAILED(rc) ? rc : setsysSetDeviceTimeZoneLocationName(&n);
}

static Result getSleepNet(std::string &out) {
    u32 v = 0;
    const Result rc = setsysGetPushNotificationActivityModeOnSleep(&v);
    if (R_SUCCEEDED(rc)) out = std::to_string(v);
    return rc;
}

static Result setSleepNet(const std::string &in) {
    if (in.size() != 1 || in[0] < '0' || in[0] > '9') return BadValue;
    return setsysSetPushNotificationActivityModeOnSleep(in[0] - '0');
}

// "never" = Never ở cả hai chế độ; còn lại là "cầm tay,TV" theo số của SetSysHandheldSleepPlan/SetSysConsoleSleepPlan.
static Result getAutoSleep(std::string &out) {
    SetSysSleepSettings s = {};
    const Result rc = setsysGetSleepSettings(&s);
    if (R_FAILED(rc)) return rc;
    if (s.handheld_sleep_plan == SetSysHandheldSleepPlan_Never && s.console_sleep_plan == SetSysConsoleSleepPlan_Never) out = "never";
    else out = std::to_string(s.handheld_sleep_plan) + "," + std::to_string(s.console_sleep_plan);
    return 0;
}

static Result setAutoSleep(const std::string &in) {
    int handheld = SetSysHandheldSleepPlan_Never, console = SetSysConsoleSleepPlan_Never;
    if (in != "never" && (sscanf(in.c_str(), "%d,%d", &handheld, &console) != 2 || handheld < 0 || handheld > 5 || console < 0 || console > 5))
        return BadValue;
    SetSysSleepSettings s = {};
    const Result rc = setsysGetSleepSettings(&s); // Giữ nguyên các cờ khác
    if (R_FAILED(rc)) return rc;
    s.handheld_sleep_plan = handheld;
    s.console_sleep_plan = console;
    return setsysSetSleepSettings(&s);
}

const std::vector<Setting> &settingsAll() {
    static const std::vector<Setting> all = {
        {"battery_percent", "Hien % pin", getBool<setsysGetBatteryPercentageFlag>, setBool<setsysSetBatteryPercentageFlag>},
        {"timezone", "Mui gio", getTimezone, setTimezone},
        {"theme", "Giao dien", getTheme, setTheme},
        {"pro_controller_wired", "Pro Controller qua cap USB", getBool<setsysGetUsbFullKeyEnableFlag>, setBool<setsysSetUsbFullKeyEnableFlag>},
        {"auto_sleep", "Auto-Sleep (cam tay + TV)", getAutoSleep, setAutoSleep},
        {"sleep_network_mode", "Mang khi sleep", getSleepNet, setSleepNet},
    };
    return all;
}

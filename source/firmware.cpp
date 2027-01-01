// Gọi dịch vụ ams:su của Atmosphere, cùng trình tự với Daybreak.
#include "firmware.hpp"
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <dirent.h>
#include <strings.h>

namespace {

struct UpdateInformation {
    u32 version;
    bool exfat_supported;
    u32 num_variations;
    u32 variation_ids[16];
};

struct ValidationInfo {
    Result result;
    Result exfat_result;
    NcmContentMetaKey invalid_key;
    NcmContentId invalid_content_id;
};

Service g_su;
TransferMemory g_tmem;

template <typename T>
Result dispatchPath(u32 cmd, const char *path, T &out) {
    return serviceDispatchOut(&g_su, cmd, out,
        .buffer_attrs = {SfBufferAttr_In | SfBufferAttr_HipcPointer | SfBufferAttr_FixedSize},
        .buffers = {{path, FS_MAX_PATH}});
}

Result setup(const char *path, bool exfat) {
    Result rc = tmemCreate(&g_tmem, 0x100000, Perm_None);
    if (R_FAILED(rc)) return rc;
    const struct {
        u8 exfat;
        u64 size;
    } in = {exfat, g_tmem.size};
    return serviceDispatchIn(&g_su, 2, in,
        .buffer_attrs = {SfBufferAttr_In | SfBufferAttr_HipcPointer | SfBufferAttr_FixedSize},
        .buffers = {{path, FS_MAX_PATH}},
        .in_num_handles = 1,
        .in_handles = {g_tmem.handle});
}

Result requestPrepare(AsyncResult *a) {
    memset(a, 0, sizeof(*a));
    Handle event = INVALID_HANDLE;
    const Result rc = serviceDispatch(&g_su, 4,
        .out_num_objects = 1,
        .out_objects = &a->s,
        .out_handle_attrs = {SfOutHandleAttr_HipcCopy},
        .out_handles = &event);
    if (R_SUCCEEDED(rc)) eventLoadRemote(&a->event, event, false);
    return rc;
}

std::string code(const char *what, Result rc) {
    char s[96];
    snprintf(s, sizeof(s), "%s (0x%x)", what, rc);
    return s;
}

u32 hosVersion(const UpdateInformation &i) {
    return MAKEHOSVERSION((i.version >> 26) & 0x3f, (i.version >> 20) & 0x3f, (i.version >> 16) & 0xf);
}

Result getInformation(const std::string &dir, UpdateInformation &out) {
    char path[FS_MAX_PATH] = {};
    strncpy(path, dir.c_str(), sizeof(path) - 1);
    return dispatchPath(0, path, out);
}

bool hasFirmware(const std::string &dir) {
    DIR *d = opendir(("sdmc:" + dir).c_str());
    if (!d) return false;
    bool found = false;
    while (const dirent *e = readdir(d)) {
        const size_t n = strlen(e->d_name);
        if (n > 9 && strcasecmp(e->d_name + n - 9, ".cnmt.nca") == 0) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

bool namedFirmware(std::string name) {
    for (char &c : name)
        if (c >= 'A' && c <= 'Z') c += 32;
    return name.find("firmware") != std::string::npos;
}

void scan(const std::string &parent, bool deeper, std::vector<std::string> &out) {
    DIR *d = opendir(("sdmc:" + (parent.empty() ? "/" : parent)).c_str());
    if (!d) return;
    std::vector<std::string> dirs;
    while (const dirent *e = readdir(d))
        if (e->d_type == DT_DIR && e->d_name[0] != '.') dirs.push_back(e->d_name);
    closedir(d);
    for (const auto &name : dirs) {
        const std::string dir = parent + "/" + name;
        if (hasFirmware(dir)) out.push_back(dir);
        else if (deeper && namedFirmware(name)) scan(dir, false, out);
    }
}

// Chờ tới khi gói cập nhật được ghi xong.
Result waitPrepared(void (*progress)(const char *, int)) {
    AsyncResult a;
    Result rc = requestPrepare(&a);
    if (R_FAILED(rc)) return rc;
    while (true) {
        rc = asyncResultWait(&a, 0);
        if (R_SUCCEEDED(rc)) {
            rc = asyncResultGet(&a);
            break;
        }
        if (rc != 0xea01) break; // 0xea01 = chưa xong
        NsSystemUpdateProgress p = {};
        if (R_SUCCEEDED(serviceDispatchOut(&g_su, 5, p)) && p.total_size > 0)
            progress("Dang ghi firmware", (int)(p.current_size * 100 / p.total_size));
        svcSleepThread(100'000'000);
    }
    asyncResultClose(&a);
    if (R_FAILED(rc)) return rc;
    u8 prepared = 0;
    rc = serviceDispatchOut(&g_su, 6, prepared);
    return R_FAILED(rc) ? rc : (prepared & 1) ? 0 : MAKERESULT(Module_Libnx, LibnxError_NotFound);
}

FwStatus run(const char *path, std::string &msg, void (*progress)(const char *, int)) {
    UpdateInformation info = {};
    Result rc = dispatchPath(0, path, info);
    if (R_FAILED(rc)) return msg = code("Thu muc khong phai firmware hop le", rc), FwStatus::Failed;

    const u32 maj = (info.version >> 26) & 0x3f, min = (info.version >> 20) & 0x3f, mic = (info.version >> 16) & 0xf;
    const u32 target = hosVersion(info);
    SetSysFirmwareVersion cur = {};
    rc = setsysGetFirmwareVersion(&cur);
    if (R_FAILED(rc)) return msg = code("Khong doc duoc firmware hien tai", rc), FwStatus::Failed;
    const u32 now = MAKEHOSVERSION(cur.major, cur.minor, cur.micro);
    char ver[64];
    snprintf(ver, sizeof(ver), "%s -> %u.%u.%u", cur.display_version, maj, min, mic);
    if (target == now) return msg = std::string("May da o ") + cur.display_version, FwStatus::UpToDate;
    if (target < now) return msg = std::string("Khong tu ha cap: ") + ver, FwStatus::Failed;

    // Firmware mới hơn bản Atmosphere hỗ trợ sẽ không khởi động được vào CFW.
    u64 supported = 0;
    rc = splInitialize();
    if (R_SUCCEEDED(rc)) {
        rc = splGetConfig(static_cast<SplConfigItem>(65011), &supported); // (major << 24) | (minor << 16) | (micro << 8)
        splExit();
    }
    if (R_FAILED(rc)) return msg = code("Khong doc duoc firmware Atmosphere ho tro", rc), FwStatus::Failed;
    if (((maj << 24) | (min << 16) | (mic << 8)) > (u32)supported)
        return msg = std::string("Atmosphere tren the chua ho tro ") + ver, FwStatus::Failed;

    progress("Dang kiem tra firmware", -1);
    ValidationInfo v = {};
    rc = dispatchPath(1, path, v);
    if (R_SUCCEEDED(rc)) rc = v.result;
    if (R_FAILED(rc)) return msg = code("Firmware thieu hoac hong file", rc), FwStatus::Failed;

    bool exfat = false; // Giữ đúng loại driver máy đang dùng, như mặc định của Daybreak
    fsIsExFatSupported(&exfat);
    exfat = exfat && info.exfat_supported && R_SUCCEEDED(v.exfat_result);

    rc = setup(path, exfat);
    if (R_FAILED(rc)) return msg = code("Khong khoi tao duoc cap nhat", rc), FwStatus::Failed;
    rc = waitPrepared(progress);
    if (R_FAILED(rc)) return msg = code("Loi khi ghi firmware", rc), FwStatus::Failed;
    progress("Dang ap dung firmware, KHONG tat may", -1);
    rc = serviceDispatch(&g_su, 7);
    if (R_FAILED(rc)) return msg = code("Loi khi ap dung firmware", rc), FwStatus::Failed;
    msg = ver;
    return FwStatus::Applied;
}

} // namespace

FwStatus firmwareUpdate(const std::string &dir, std::string &message, void (*progress)(const char *, int)) {
    char path[FS_MAX_PATH] = {};
    strncpy(path, dir.c_str(), sizeof(path) - 1);
    const Result rc = smGetService(&g_su, "ams:su");
    if (R_FAILED(rc)) return message = code("Khong mo duoc ams:su", rc), FwStatus::Failed;
    const FwStatus s = run(path, message, progress);
    serviceClose(&g_su);
    tmemClose(&g_tmem);
    return s;
}

std::vector<Firmware> firmwareFind() {
    std::vector<Firmware> out;
    if (R_FAILED(smGetService(&g_su, "ams:su"))) return out;
    std::vector<std::string> dirs;
    scan("", true, dirs);
    for (const auto &d : dirs) {
        UpdateInformation info = {};
        if (R_SUCCEEDED(getInformation(d, info))) out.push_back({d, hosVersion(info)});
    }
    serviceClose(&g_su);
    std::sort(out.begin(), out.end(), [](const Firmware &a, const Firmware &b) { return a.version > b.version; });
    return out;
}

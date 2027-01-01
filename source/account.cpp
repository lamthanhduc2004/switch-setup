// Định dạng dữ liệu liên kết dựa trên Linkalho (GPL-3.0), https://github.com/impeeza/linkalho
#include "account.hpp"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/stat.h>
#include <vector>
#include "avatar_bin.h"

static Result getAdministrator(AccountUid uid, Service *out) {
    return serviceDispatchIn(accountGetServiceSession(), 250, uid, .out_num_objects = 1, .out_objects = out);
}

static Result isLinked(AccountUid uid, bool &out) {
    Service admin;
    Result rc = getAdministrator(uid, &admin);
    if (R_FAILED(rc)) return rc;
    u8 v = 0;
    rc = serviceDispatchOut(&admin, 250, v);
    serviceClose(&admin);
    // ResultNetworkServiceAccountRegistrationRequired: user chưa từng liên kết.
    if (rc == MAKERESULT(124, 200)) {
        out = false;
        return 0;
    }
    out = v & 1;
    return rc;
}

static Result createUser(const std::string &nickname) {
    Service *acc = accountGetServiceSession();
    AccountUid uid = {};
    Result rc = serviceDispatchOut(acc, 200, uid); // BeginUserRegistration
    if (R_FAILED(rc)) return rc;

    Service editor;
    rc = serviceDispatchIn(acc, 205, uid, .out_num_objects = 1, .out_objects = &editor); // GetProfileEditor
    if (R_SUCCEEDED(rc)) {
        AccountProfileBase base = {};
        base.uid = uid;
        base.lastEditTimestamp = time(nullptr);
        strncpy(base.nickname, nickname.c_str(), sizeof(base.nickname) - 1);
        AccountUserData data = {};
        data.iconID = 1;
        rc = serviceDispatchIn(&editor, 101, base, // StoreWithImage
            .buffer_attrs = {SfBufferAttr_FixedSize | SfBufferAttr_HipcPointer | SfBufferAttr_In,
                             SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{&data, sizeof(data)}, {avatar_bin, avatar_bin_size}});
        serviceClose(&editor);
    }
    if (R_SUCCEEDED(rc)) rc = serviceDispatchIn(acc, 201, uid); // CompleteUserRegistration
    if (R_FAILED(rc)) serviceDispatchIn(acc, 202, uid);         // CancelUserRegistration
    return rc;
}

Result accountEnsureUser(const std::string &nickname, bool &created) {
    created = false;
    Result rc = accountInitialize(AccountServiceType_Administrator);
    if (R_FAILED(rc)) return rc;
    s32 n = 0;
    rc = accountGetUserCount(&n);
    if (R_SUCCEEDED(rc) && n == 0) {
        rc = createUser(nickname);
        created = R_SUCCEEDED(rc);
    }
    accountExit();
    return rc;
}

static std::string uidName(const AccountUid &u) {
    char s[40];
    snprintf(s, sizeof(s), "%08x-%04x-%04x-%02x%02x-%08x%04x", (u32)u.uid[0], (u32)(u.uid[0] >> 32) & 0xffff,
             (u32)(u.uid[0] >> 48), (u32)u.uid[1] & 0xff, (u32)(u.uid[1] >> 8) & 0xff, (u32)(u.uid[1] >> 32),
             (u32)(u.uid[1] >> 16) & 0xffff);
    return s;
}

static std::string randomText(size_t len) {
    static const char chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    std::string s(len, '0');
    for (auto &c : s) c = chars[randomGet64() % (sizeof(chars) - 1)];
    return s;
}

static bool writeFile(const std::string &path, const std::string &data) {
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    return (fclose(f) == 0) && ok;
}

static bool linkOne(const AccountUid &uid, const std::string &country) {
    // Bit cao luôn bật để ID đủ 16 chữ số hex, khớp với tên file mà hệ thống tìm.
    const u64 nas = randomGet64() | (1ull << 63);
    char id[17];
    snprintf(id, sizeof(id), "%016lx", nas);

    u64 lang = 0;
    std::string locale = "en-US";
    if (R_SUCCEEDED(setInitialize())) {
        if (R_SUCCEEDED(setGetSystemLanguage(&lang)) && lang) locale.assign((char *)&lang, strnlen((char *)&lang, 8));
        setExit();
    }
    TimeLocationName tz = {};
    if (R_FAILED(setsysGetDeviceTimeZoneLocationName(&tz))) strcpy(tz.name, "Asia/Bangkok");

    const u64 head[5] = {randomGet64(), 0x0000006E00000001, nas, 0x0000000100000001, randomGet64()};
    const std::string baas = std::string((const char *)head, sizeof(head)) + randomText(40);
    const std::string json = std::string("{\"id\":\"") + id + "\",\"language\":\"" + locale + "\",\"timezone\":\"" + tz.name +
        "\",\"country\":\"" + country + "\",\"analyticsOptedIn\":false,\"gender\":\"male\",\"emailOptedIn\":false,"
        "\"birthday\":\"1980-01-01\",\"isChild\":false,\"email\":\"•\",\"screenName\":\"•\",\"region\":\"\",\"loginId\":\"•\","
        "\"nickname\":\"•\",\"isNnLinked\":false,\"isTwitterLinked\":false,\"isFacebookLinked\":false,\"isGoogleLinked\":false}";

    return writeFile(std::string("account:/su/nas/") + id + ".dat", randomText(128)) &&
           writeFile(std::string("account:/su/nas/") + id + "_user.json", json) &&
           writeFile("account:/su/baas/" + uidName(uid) + ".dat", baas);
}

Result accountLinkAll(const std::string &country, int &linked) {
    linked = 0;
    Result rc = accountInitialize(AccountServiceType_Administrator);
    if (R_FAILED(rc)) return rc;
    AccountUid uids[ACC_USER_LIST_SIZE];
    s32 n = 0;
    rc = accountListAllUsers(uids, ACC_USER_LIST_SIZE, &n);
    std::vector<AccountUid> todo;
    for (s32 i = 0; i < n && R_SUCCEEDED(rc); i++) {
        bool l = false;
        rc = isLinked(uids[i], l);
        if (R_SUCCEEDED(rc) && !l) todo.push_back(uids[i]); // Không đụng user đã liên kết
    }
    accountExit();
    if (R_FAILED(rc) || todo.empty()) return rc;

    // Save của account chỉ mở được khi dịch vụ này đã dừng.
    rc = pmshellInitialize();
    if (R_FAILED(rc)) return rc;
    pmshellTerminateProgram(0x010000000000000C); // bcat
    pmshellTerminateProgram(0x010000000000001E); // account
    pmshellTerminateProgram(0x010000000000003E); // olsc
    pmshellExit();

    FsFileSystem fs;
    for (int i = 0; i < 20; i++) {
        rc = fsOpen_SystemSaveData(&fs, FsSaveDataSpaceId_System, 0x8000000000000010, AccountUid{});
        if (R_SUCCEEDED(rc)) break;
        svcSleepThread(100'000'000);
    }
    if (R_FAILED(rc)) return rc;
    if (fsdevMountDevice("account", fs) < 0) {
        fsFsClose(&fs);
        return MAKERESULT(Module_Libnx, LibnxError_IoError);
    }
    mkdir("account:/su/baas", 0777);
    mkdir("account:/su/nas", 0777);
    bool ok = true;
    for (const auto &u : todo) ok = ok && linkOne(u, country);
    // Chỉ commit khi mọi file đã ghi đủ; không commit thì save giữ nguyên như cũ.
    rc = ok ? fsdevCommitDevice("account") : MAKERESULT(Module_Libnx, LibnxError_IoError);
    fsdevUnmountDevice("account");
    if (R_SUCCEEDED(rc)) linked = todo.size();
    return rc;
}

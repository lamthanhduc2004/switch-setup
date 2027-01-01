#include "wifi.hpp"
#include <cstring>
#include <vector>

constexpr Result BadInput = MAKERESULT(Module_Libnx, LibnxError_BadInput);

// Bản libnx phát hành chưa có các khai báo này (chỉ có trên nhánh master).
namespace {
constexpr u8 ProfileUser = 1;
constexpr u32 AuthOpen = 1, AuthWpa2Psk = 6;
constexpr u32 EncNone = 1, EncAes = 4;

struct ProfileInfo { // nn::nifm::detail::sf::NetworkProfileBasicInfo
    Uuid uuid;
    char name[0x40];
    u8 profile_type;
    u8 interface_type;
    u8 ssid_len;
    char ssid[0x20];
    u8 authentication;
    u8 encryption;
};
static_assert(sizeof(ProfileInfo) == 0x75);

Result enumerateProfiles(ProfileInfo *out, s32 max, s32 &total) {
    Service *s = nifmGetServiceSession_GeneralService();
    serviceAssumeDomain(s);
    return serviceDispatchInOut(s, 7, ProfileUser, total,
        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
        .buffers = {{out, sizeof(*out) * max}});
}
} // namespace

Result wifiFind(const std::string &ssid, bool &found, Uuid &uuid) {
    found = false;
    std::vector<ProfileInfo> list(32); // Switch lưu tối đa 32 mạng
    s32 total = 0;
    const Result rc = enumerateProfiles(list.data(), list.size(), total);
    if (R_FAILED(rc)) return rc;
    for (s32 i = 0; i < total && i < (s32)list.size(); i++) {
        if (list[i].ssid_len == ssid.size() && memcmp(list[i].ssid, ssid.data(), ssid.size()) == 0) {
            found = true;
            uuid = list[i].uuid;
            break;
        }
    }
    return 0;
}

Result wifiSave(const std::string &ssid, const std::string &password, bool hidden) {
    if (ssid.empty() || ssid.size() > 0x20) return BadInput;
    // WPA2: 8-63 ký tự. Mật khẩu rỗng = mạng mở.
    if (!password.empty() && (password.size() < 8 || password.size() > 63)) return BadInput;

    NifmNetworkProfileData p = {};
    bool found;
    Result rc = wifiFind(ssid, found, p.uuid); // Có rồi thì ghi đè, không tạo bản trùng
    if (R_FAILED(rc)) return rc;

    memcpy(p.network_name, ssid.data(), ssid.size());
    p.unk_x50 = ProfileUser;
    p.unk_x54 = NifmInternetConnectionType_WiFi;
    p.unk_x58 = 1; // IsAutoConnect
    p.unk_x59 = 1; // IsLargeCapacity

    auto &w = p.wireless_setting_data;
    w.ssid_len = ssid.size();
    memcpy(w.ssid, ssid.data(), ssid.size());
    w.unk_x22 = hidden;                                                                  // IsNonBroadcast
    w.unk_x24 = password.empty() ? AuthOpen : AuthWpa2Psk; // Authentication
    w.unk_x28 = password.empty() ? EncNone : EncAes;             // Encryption
    // SharedKey: byte đầu là độ dài, khoá nằm từ byte thứ hai.
    w.passphrase[0] = password.size();
    memcpy(w.passphrase + 1, password.data(), password.size());

    p.ip_setting_data.ip_address_setting.is_automatic = 1;
    p.ip_setting_data.dns_setting.is_automatic = 1;
    p.ip_setting_data.mtu = 1400;

    Uuid out;
    return nifmSetNetworkProfile(&p, &out);
}

Result wifiRemove(const std::string &ssid) {
    bool found;
    Uuid uuid;
    Result rc = wifiFind(ssid, found, uuid);
    if (R_FAILED(rc) || !found) return rc;
    // libnx chưa bọc RemoveNetworkProfile (IGeneralService cmd 10).
    Service *s = nifmGetServiceSession_GeneralService();
    serviceAssumeDomain(s);
    return serviceDispatchIn(s, 10, uuid);
}

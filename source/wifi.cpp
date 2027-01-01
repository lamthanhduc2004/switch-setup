#include "wifi.hpp"
#include <cstring>
#include <vector>

constexpr Result BadInput = MAKERESULT(Module_Libnx, LibnxError_BadInput);

Result wifiFind(const std::string &ssid, bool &found, Uuid &uuid) {
    found = false;
    std::vector<NifmNetworkProfileBasicInfo> list(32); // Switch lưu tối đa 32 mạng
    s32 total = 0;
    const Result rc = nifmEnumerateNetworkProfiles(NifmNetworkProfileType_User, list.data(), list.size(), &total);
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
    p.unk_x50 = NifmNetworkProfileType_User;
    p.unk_x54 = NifmInternetConnectionType_WiFi;
    p.unk_x58 = 1; // IsAutoConnect
    p.unk_x59 = 1; // IsLargeCapacity

    auto &w = p.wireless_setting_data;
    w.ssid_len = ssid.size();
    memcpy(w.ssid, ssid.data(), ssid.size());
    w.unk_x22 = hidden;                                                                  // IsNonBroadcast
    w.unk_x24 = password.empty() ? NifmAuthentication_Open : NifmAuthentication_Wpa2Psk; // Authentication
    w.unk_x28 = password.empty() ? NifmEncryption_None : NifmEncryption_Aes;             // Encryption
    memcpy(w.passphrase, password.data(), password.size());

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

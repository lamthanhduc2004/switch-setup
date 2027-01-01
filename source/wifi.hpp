#pragma once
#include <string>
#include <switch.h>

// Cần nifmInitialize(NifmServiceType_Admin).
Result wifiFind(const std::string &ssid, bool &found, Uuid &uuid);
Result wifiSave(const std::string &ssid, const std::string &password, bool hidden);
Result wifiRemove(const std::string &ssid);

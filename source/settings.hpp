#pragma once
#include <string>
#include <vector>
#include <switch.h>

// Mỗi cài đặt đọc/ghi qua chuỗi, nên backup, so sánh và hoàn tác dùng chung một đường.
struct Setting {
    const char *key;
    const char *label;
    Result (*get)(std::string &out);
    Result (*set)(const std::string &in);
};

constexpr Result BadValue = MAKERESULT(Module_Libnx, LibnxError_BadInput);

const std::vector<Setting> &settingsAll();

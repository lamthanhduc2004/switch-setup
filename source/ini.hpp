#pragma once
#include <map>
#include <string>

using Ini = std::map<std::string, std::string>;

// Đọc "key = value". Bỏ dòng trống, dòng bắt đầu bằng ; hoặc #. Trả về false nếu không mở được.
bool iniLoad(const char *path, Ini &out);
bool iniSave(const char *path, const Ini &in);
std::string iniGet(const Ini &ini, const char *key, const char *fallback = "");

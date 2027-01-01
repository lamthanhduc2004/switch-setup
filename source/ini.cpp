#include "ini.hpp"
#include <cstdio>

static std::string trim(const std::string &s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

bool iniLoad(const char *path, Ini &out) {
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char buf[512];
    bool first = true;
    while (fgets(buf, sizeof(buf), f)) {
        std::string line = buf;
        if (first && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3); // BOM của Notepad
        first = false;
        line = trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        const size_t eq = line.find('='); // Chỉ tách ở dấu = đầu tiên: mật khẩu có thể chứa =
        if (eq == std::string::npos) continue;
        out[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    fclose(f);
    return true;
}

bool iniSave(const char *path, const Ini &in) {
    FILE *f = fopen(path, "w");
    if (!f) return false;
    bool ok = true;
    for (const auto &[k, v] : in) ok &= fprintf(f, "%s = %s\n", k.c_str(), v.c_str()) > 0;
    return (fclose(f) == 0) && ok;
}

std::string iniGet(const Ini &ini, const char *key, const char *fallback) {
    const auto it = ini.find(key);
    return it == ini.end() ? fallback : it->second;
}

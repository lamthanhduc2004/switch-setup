#pragma once
#include <string>
#include <vector>
#include <switch.h>

enum class FwStatus { Applied, UpToDate, Failed };

struct Firmware {
    std::string dir; // Không có tiền tố "sdmc:"
    u32 version;     // MAKEHOSVERSION
};

// Mọi thư mục firmware hợp lệ ở gốc thẻ và trong các thư mục có tên chứa "firmware", bản mới nhất đứng đầu.
std::vector<Firmware> firmwareFind();
// message giải thích kết quả; progress nhận 0-100, hoặc -1 nếu không rõ.
FwStatus firmwareUpdate(const std::string &dir, std::string &message, void (*progress)(const char *stage, int percent));

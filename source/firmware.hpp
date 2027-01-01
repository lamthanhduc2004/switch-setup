#pragma once
#include <string>
#include <switch.h>

enum class FwStatus { Applied, UpToDate, Failed };

// dir không có tiền tố "sdmc:". message giải thích kết quả; progress nhận 0-100.
FwStatus firmwareUpdate(const std::string &dir, std::string &message, void (*progress)(const char *stage, int percent));

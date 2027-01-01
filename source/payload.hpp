#pragma once
#include <string>
#include <switch.h>

// Kiểm tra và chuẩn bị để lần khởi động lại kế tiếp mở payload (đường dẫn không có "sdmc:"). Chưa đổi gì trong máy
// ngoài một mục trong bootloader/ini. false: error là lý do.
bool payloadPrepare(const std::string &path, std::string &error);
// Gọi ngay trước khi khởi động lại.
Result payloadArm();

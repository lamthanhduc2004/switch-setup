#pragma once
#include <string>

// Lấy giờ từ máy chủ NTP rồi đặt cho máy. Cần đang có mạng. message là giờ UTC mới hoặc lý do lỗi.
bool clockSync(std::string &message);

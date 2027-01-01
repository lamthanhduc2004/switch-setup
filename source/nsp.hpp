#pragma once
#include <string>
#include <switch.h>

enum class NspStatus { Installed, UpToDate, Failed };

// File .nsp ở gốc thẻ có "[<title id>]" trong tên; nhiều bản thì lấy số [v...] lớn nhất. Rỗng nếu không có.
std::string nspFind(u64 tid);
// Cài một ứng dụng (không ticket) vào thẻ SD. Chỉ gỡ bản cũ sau khi bản mới đã ghi và khớp SHA-256.
NspStatus nspInstall(const std::string &path, u64 tid, std::string &message, void (*progress)(const char *stage, int percent));

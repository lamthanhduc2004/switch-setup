#pragma once
#include <string>
#include <switch.h>

// Tạo một user nếu máy chưa có user nào.
Result accountEnsureUser(const std::string &nickname, bool &created);
// Liên kết ngoại tuyến mọi user chưa liên kết. Dừng dịch vụ account nên phải khởi động lại ngay sau đó.
Result accountLinkAll(const std::string &country, int &linked);

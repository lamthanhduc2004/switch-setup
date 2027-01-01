#pragma once
#include <string>
#include <switch.h>

// nroPath có tiền tố "sdmc:". Lấy icon từ chính file NRO.
Result forwarderInstall(const std::string &nroPath, const std::string &name);

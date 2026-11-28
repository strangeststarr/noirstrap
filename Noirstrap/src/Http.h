#pragma once
#include <string>
#include <functional>
#include <filesystem>
#include <cstdint>

namespace http {

// Returns HTTP status (0 on transport failure). Body in `out`.
int Get(const std::string& url, std::string& out,
        const std::function<void(uint64_t done, uint64_t total)>& progress = {});

} // namespace http

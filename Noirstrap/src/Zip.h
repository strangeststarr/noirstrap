#pragma once
#include <string>
#include <filesystem>

namespace zip {

// Extracts a zip held in memory into `dest`. Supports stored + deflate entries.
bool ExtractAll(const std::string& data, const std::filesystem::path& dest, std::string& err);

}

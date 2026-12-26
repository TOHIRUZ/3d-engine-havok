#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace engine {

// Paths and interface text both use UTF-8, while Windows APIs default to a legacy code page.
std::filesystem::path pathFromUtf8(std::string_view text);
std::string pathToUtf8(const std::filesystem::path& path);

// Throws std::runtime_error with a message for the user when the file cannot be read.
std::vector<char> readFile(const std::filesystem::path& path);

} // namespace engine

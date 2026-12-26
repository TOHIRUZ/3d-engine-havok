#pragma once

#include <cstdint>
#include <filesystem>
#include <span>

namespace engine {

// Writes a 24-bit BMP from tightly packed 4-byte pixels, top row first.
void writeBmp(const std::filesystem::path& path, std::uint32_t width, std::uint32_t height,
              std::span<const std::uint8_t> pixels, bool pixelsAreBgra);

} // namespace engine

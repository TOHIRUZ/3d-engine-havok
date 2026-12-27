#pragma once

#include "assets/Model.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

// Texture files from asset sites and painting programs are recognized by their names, for example
// "Wall_BaseColor.png" and "Wall_Normal.png". Everything about those names is here.
namespace engine {

enum class MapKind {
    Color,
    Normal,
    Roughness,
    Glossiness,
    Metallic,
    Occlusion,
    Height,
    Opacity,
    Emissive,
    Packed, // Occlusion, roughness and metal in red, green and blue.
    Unknown
};

struct TextureFile {
    std::filesystem::path path;
    std::string set; // Simplified name without the suffix; files of one material share it.
    MapKind kind = MapKind::Unknown;
};

TextureFile classifyTexture(const std::filesystem::path& path);
bool isImageFile(const std::filesystem::path& path);

// Letters and digits in lower case. Everything beyond ASCII is kept.
std::string simplified(std::string_view name);

// Whether the name says that green points down in this normal map, as DirectX expects.
bool hasInvertedGreen(std::string_view fileName);

// Replaces the values of some channels by their opposite.
void invert(TextureData& texture, std::size_t firstChannel = 0, std::size_t channels = 3);

// Red channel at the place of a pixel of `grid`, which may have another size.
std::uint8_t redAt(const TextureData& texture, std::uint32_t x, std::uint32_t y, const TextureData& grid);

} // namespace engine

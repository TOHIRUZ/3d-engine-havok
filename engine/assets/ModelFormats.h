#pragma once

#include "assets/Model.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Shared by the readers of the model formats; everything else uses Model.h.
namespace engine {

// A file that a model needs, and the name under which its copy is found next to the model's copy.
struct ModelFile {
    std::filesystem::path source;
    std::filesystem::path name;
};

Model loadGltf(const std::filesystem::path& path);
std::vector<ModelFile> gltfFiles(const std::filesystem::path& path);

// Also reads .obj.
Model loadFbx(const std::filesystem::path& path);
std::vector<ModelFile> fbxFiles(const std::filesystem::path& path);

// Turns parts in metres into the form that Model describes.
void finishModel(Model& model);

// Reads PNG, JPEG, TGA, BMP and PSD, and shrinks very large images. Returns nothing for others.
std::optional<TextureData> decodeImage(std::span<const std::uint8_t> encoded);

std::string lowerCase(std::string text);
std::string lowerCaseExtension(const std::filesystem::path& path);

} // namespace engine

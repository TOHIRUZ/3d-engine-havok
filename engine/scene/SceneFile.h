#pragma once

#include "core/Path.h"
#include "scene/Scene.h"

#include <filesystem>
#include <string>
#include <string_view>

namespace engine {

// Scenes are stored as readable JSON. All functions throw std::runtime_error with a message for
// the user when a file cannot be read, written or understood.
std::string sceneToJson(const Scene& scene);
Scene sceneFromJson(std::string_view text);
void saveScene(const Scene& scene, const std::filesystem::path& path);
Scene loadScene(const std::filesystem::path& path);

} // namespace engine

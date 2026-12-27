#pragma once

#include "assets/SurfaceMaps.h"
#include "renderer/Renderer.h"

#include <map>
#include <optional>
#include <string>

namespace engine {

// Loads texture maps the first time they are needed and keeps them on the graphics card.
class MaterialTextures {
public:
    explicit MaterialTextures(Renderer& renderer) : renderer_(renderer) {}

    // Null when the maps cannot be loaded; the reason is logged once.
    const MaterialMaps* find(const std::string& folder);

private:
    Renderer& renderer_;
    std::map<std::string, std::optional<MaterialMaps>> maps_;
};

// Covers a surface with the maps. Its color stays as a tint.
void applyMaps(Surface& surface, const MaterialMaps& maps, float scale = 1.0f, float relief = 1.0f);

} // namespace engine

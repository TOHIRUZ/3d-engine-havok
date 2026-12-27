#include "scene/MaterialTextures.h"

#include "core/Log.h"
#include "core/Path.h"

namespace engine {

const MaterialMaps* MaterialTextures::find(const std::string& folder) {
    const auto [found, isNew] = maps_.try_emplace(folder);
    std::optional<MaterialMaps>& maps = found->second;
    if (isNew) {
        try {
            const std::filesystem::path path = pathFromUtf8(folder);
            const MaterialInfo info = loadMaterialInfo(path);
            const SurfaceMaps loaded = loadSurfaceMaps(path);
            MaterialMaps result;
            result.color = renderer_.createTexture(loaded.color);
            if (loaded.normal) {
                result.normal = renderer_.createTexture(*loaded.normal);
            }
            result.surface = renderer_.createTexture(loaded.surface);
            result.averageColor = loaded.averageColor;
            result.size = info.size;
            result.depth = loaded.hasHeight ? info.depth : 0.0f;
            maps = result;
        } catch (const std::exception& error) {
            logError(error.what());
        }
    }
    return maps ? &*maps : nullptr;
}

void applyMaps(Surface& surface, const MaterialMaps& maps, float scale, float relief) {
    surface.baseColorTexture = maps.color;
    surface.normalTexture = maps.normal;
    surface.metallicRoughnessTexture = maps.surface;
    surface.occlusionTexture = maps.surface;
    surface.roughness = 1.0f;
    surface.metallic = 1.0f;
    surface.normalScale = relief;
    surface.projectedSize = maps.size * scale;
    surface.depth = maps.depth * scale * relief;
    surface.grid = false;
}

} // namespace engine

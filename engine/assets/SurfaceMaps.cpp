#include "assets/SurfaceMaps.h"

#include "assets/ModelFormats.h"
#include "assets/TextureFiles.h"
#include "core/Log.h"
#include "core/Path.h"

#include <glm/gtc/color_space.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <future>
#include <set>
#include <stdexcept>
#include <utility>

namespace engine {
namespace {

constexpr const char* kInfoFile = "material.json";

std::vector<TextureFile> imagesIn(const std::filesystem::path& folder) {
    std::vector<TextureFile> images;
    std::error_code ignored;
    for (const auto& entry : std::filesystem::directory_iterator(folder.empty() ? "." : folder, ignored)) {
        if (isImageFile(entry.path())) {
            images.push_back(classifyTexture(entry.path()));
        }
    }
    // The order in which systems list files differs.
    std::sort(images.begin(), images.end(),
              [](const TextureFile& a, const TextureFile& b) { return a.path < b.path; });
    return images;
}

const TextureFile* find(const std::vector<TextureFile>& images, const std::string& set, MapKind kind) {
    const TextureFile* found = nullptr;
    for (const TextureFile& image : images) {
        if (image.set == set && image.kind == kind) {
            // Of two normal maps the one that needs no conversion is better.
            if (!found || hasInvertedGreen(pathToUtf8(found->path.filename()))) {
                found = &image;
            }
        }
    }
    return found;
}

const TextureFile* findColor(const std::vector<TextureFile>& images) {
    const auto found = std::find_if(images.begin(), images.end(),
                                    [](const TextureFile& image) { return image.kind == MapKind::Color; });
    return found == images.end() ? nullptr : &*found;
}

std::optional<TextureData> read(const TextureFile* image) {
    if (!image) {
        return std::nullopt;
    }
    const std::vector<char> bytes = readFile(image->path);
    std::optional<TextureData> texture =
        decodeImage({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    if (!texture) {
        logWarning("Не удалось прочитать текстуру " + pathToUtf8(image->path));
    }
    return texture;
}

glm::vec3 averageOf(const TextureData& texture) {
    std::array<float, 256> linear;
    for (std::size_t i = 0; i < linear.size(); ++i) {
        linear[i] = glm::convertSRGBToLinear(glm::vec3(static_cast<float>(i) / 255.0f)).x;
    }
    glm::dvec3 sum(0.0);
    for (std::size_t i = 0; i < texture.pixels.size(); i += 4) {
        sum += glm::dvec3(linear[texture.pixels[i]], linear[texture.pixels[i + 1]], linear[texture.pixels[i + 2]]);
    }
    return glm::vec3(sum / static_cast<double>(std::max<std::size_t>(texture.pixels.size() / 4, 1)));
}

// Uses the whole range of the image, because many height maps are nearly flat grey.
void stretch(TextureData& height) {
    std::array<std::size_t, 256> histogram{};
    for (std::size_t i = 0; i < height.pixels.size(); i += 4) {
        ++histogram[height.pixels[i]];
    }
    const std::size_t ignored = height.pixels.size() / 4 / 500; // Single odd pixels do not count.
    const auto bound = [&](int first, int step) {
        std::size_t seen = 0;
        int value = first;
        while (value + step >= 0 && value + step < 256 && (seen += histogram[static_cast<std::size_t>(value)]) <= ignored) {
            value += step;
        }
        return value;
    };
    const int low = bound(0, 1);
    const int range = std::max(bound(255, -1) - low, 1);
    for (std::size_t i = 0; i < height.pixels.size(); i += 4) {
        height.pixels[i] = static_cast<std::uint8_t>(std::clamp((height.pixels[i] - low) * 255 / range, 0, 255));
    }
}

std::string readableName(const std::filesystem::path& folder) {
    std::string name = pathToUtf8(folder.filename());
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

} // namespace

SurfaceMaps loadSurfaceMaps(const std::filesystem::path& folder) {
    const std::string failure = "Не удалось открыть материал " + pathToUtf8(folder) + ": ";
    try {
        const std::vector<TextureFile> images = imagesIn(folder);
        const TextureFile* const colorFile = findColor(images);
        if (!colorFile) {
            throw std::runtime_error("в папке нет текстуры цвета, например Wall_Color.jpg");
        }
        const auto start = [&](MapKind kind) {
            return std::async(std::launch::async, [&images, colorFile, kind] { return read(find(images, colorFile->set, kind)); });
        };
        auto normalResult = start(MapKind::Normal);
        auto packedResult = start(MapKind::Packed);
        auto roughnessResult = start(MapKind::Roughness);
        auto glossinessResult = start(MapKind::Glossiness);
        auto metallicResult = start(MapKind::Metallic);
        auto occlusionResult = start(MapKind::Occlusion);
        auto heightResult = start(MapKind::Height);

        std::optional<TextureData> color = read(colorFile);
        if (!color) {
            throw std::runtime_error("текстура цвета повреждена");
        }
        SurfaceMaps maps;
        maps.color = std::move(*color);
        maps.color.srgb = true;
        maps.averageColor = averageOf(maps.color);

        maps.normal = normalResult.get();
        if (maps.normal && hasInvertedGreen(pathToUtf8(find(images, colorFile->set, MapKind::Normal)->path.filename()))) {
            invert(*maps.normal, 1, 1);
        }

        const std::optional<TextureData> packed = packedResult.get();
        std::optional<TextureData> roughness = roughnessResult.get();
        if (std::optional<TextureData> glossiness = glossinessResult.get(); glossiness && !roughness) {
            invert(*glossiness);
            roughness = std::move(glossiness);
        }
        const std::optional<TextureData> metallic = metallicResult.get();
        const std::optional<TextureData> occlusion = occlusionResult.get();
        std::optional<TextureData> height = heightResult.get();
        if (height) {
            stretch(*height);
            maps.hasHeight = true;
        }
        // The largest map decides the size of the combined one.
        maps.surface = {1, 1, false, {}};
        for (const std::optional<TextureData>* map : {&packed, &std::as_const(roughness), &metallic, &occlusion,
                                                      &std::as_const(height)}) {
            if (*map && (*map)->width > maps.surface.width) {
                maps.surface.width = (*map)->width;
                maps.surface.height = (*map)->height;
            }
        }
        maps.surface.pixels.resize(std::size_t{maps.surface.width} * maps.surface.height * 4);
        std::uint8_t* pixel = maps.surface.pixels.data();
        for (std::uint32_t y = 0; y < maps.surface.height; ++y) {
            for (std::uint32_t x = 0; x < maps.surface.width; ++x, pixel += 4) {
                const auto value = [&](const std::optional<TextureData>& map, std::size_t packedChannel, int missing) {
                    if (map) {
                        return redAt(*map, x, y, maps.surface);
                    }
                    if (packed) {
                        const std::size_t column = std::size_t{x} * packed->width / maps.surface.width;
                        const std::size_t row = std::size_t{y} * packed->height / maps.surface.height;
                        return packed->pixels[(row * packed->width + column) * 4 + packedChannel];
                    }
                    return static_cast<std::uint8_t>(missing);
                };
                pixel[0] = value(occlusion, 0, 255);
                pixel[1] = value(roughness, 1, 200);
                pixel[2] = value(metallic, 2, 0);
                pixel[3] = height ? redAt(*height, x, y, maps.surface) : std::uint8_t{255};
            }
        }
        return maps;
    } catch (const std::exception& error) {
        throw std::runtime_error(failure + error.what());
    }
}

MaterialInfo loadMaterialInfo(const std::filesystem::path& folder) {
    MaterialInfo info;
    info.name = readableName(folder);
    const std::filesystem::path file = folder / kInfoFile;
    std::error_code ignored;
    if (!std::filesystem::exists(file, ignored)) {
        return info;
    }
    try {
        const nlohmann::json json = nlohmann::json::parse(readFile(file));
        info.name = json.value("name", info.name);
        info.size = std::clamp(json.value("size", info.size), 0.01f, 1000.0f);
        info.depth = std::clamp(json.value("depth", info.depth), 0.0f, info.size * 0.25f);
        return info;
    } catch (const nlohmann::json::exception&) {
        throw std::runtime_error("Файл " + pathToUtf8(file) + " повреждён");
    }
}

bool isMaterialFolder(const std::filesystem::path& folder) { return findColor(imagesIn(folder)) != nullptr; }

std::vector<std::filesystem::path> importMaterials(std::span<const std::filesystem::path> sources,
                                                   const std::filesystem::path& target) {
    std::vector<std::filesystem::path> results;
    std::set<std::pair<std::filesystem::path, std::string>> done; // All maps of a set are often dropped together.
    for (const std::filesystem::path& source : sources) {
        try {
            const bool isFolder = std::filesystem::is_directory(source);
            const std::filesystem::path folder = isFolder ? source : source.parent_path();
            const std::vector<TextureFile> images = imagesIn(folder);
            const TextureFile* const color =
                isFolder ? findColor(images) : find(images, classifyTexture(source).set, MapKind::Color);
            if (!color) {
                throw std::runtime_error("нет текстуры цвета, например Wall_Color.jpg");
            }
            if (!done.emplace(folder, color->set).second) {
                continue;
            }
            std::string name = isFolder ? pathToUtf8(source.filename()) : color->set;
            if (name.empty()) {
                name = "material";
            }
            std::filesystem::path result = target / pathFromUtf8(name);
            for (int number = 2; std::filesystem::exists(result); ++number) {
                result = target / pathFromUtf8(name + "_" + std::to_string(number));
            }
            std::filesystem::create_directories(result);
            for (const TextureFile& image : images) {
                if (image.set == color->set && image.kind != MapKind::Unknown) {
                    std::filesystem::copy_file(image.path, result / image.path.filename());
                }
            }
            if (isFolder && std::filesystem::exists(folder / kInfoFile)) {
                std::filesystem::copy_file(folder / kInfoFile, result / kInfoFile);
            }
            results.push_back(result);
        } catch (const std::exception& error) {
            throw std::runtime_error("Не удалось добавить материал " + pathToUtf8(source.filename()) + ": " + error.what());
        }
    }
    return results;
}

} // namespace engine

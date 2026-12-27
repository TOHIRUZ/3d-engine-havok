#include "assets/TextureFiles.h"

#include "assets/ModelFormats.h"
#include "core/Path.h"

#include <cctype>

namespace engine {
namespace {

struct MapSuffix {
    std::string_view text;
    MapKind kind;
};
constexpr MapSuffix kSuffixes[] = {
    {"basecolor", MapKind::Color},      {"albedotransparency", MapKind::Color},
    {"basecolour", MapKind::Color},     {"albedo", MapKind::Color},
    {"diffuse", MapKind::Color},        {"diff", MapKind::Color},
    {"dif", MapKind::Color},            {"color", MapKind::Color},
    {"colour", MapKind::Color},         {"col", MapKind::Color},
    {"alb", MapKind::Color},            {"bc", MapKind::Color},
    {"d", MapKind::Color},              {"normalopengl", MapKind::Normal},
    {"normaldirectx", MapKind::Normal}, {"normalgl", MapKind::Normal},
    {"normaldx", MapKind::Normal},      {"norgl", MapKind::Normal},
    {"nordx", MapKind::Normal},         {"normalmap", MapKind::Normal},
    {"normal", MapKind::Normal},        {"norm", MapKind::Normal},
    {"nrm", MapKind::Normal},           {"nor", MapKind::Normal},
    {"n", MapKind::Normal},             {"roughness", MapKind::Roughness},
    {"rough", MapKind::Roughness},      {"rgh", MapKind::Roughness},
    {"r", MapKind::Roughness},          {"glossiness", MapKind::Glossiness},
    {"gloss", MapKind::Glossiness},     {"metalness", MapKind::Metallic},
    {"metallic", MapKind::Metallic},    {"metal", MapKind::Metallic},
    {"m", MapKind::Metallic},           {"ambientocclusion", MapKind::Occlusion},
    {"mixedao", MapKind::Occlusion},    {"occlusion", MapKind::Occlusion},
    {"ao", MapKind::Occlusion},         {"opacity", MapKind::Opacity},
    {"alpha", MapKind::Opacity},        {"mask", MapKind::Opacity},
    {"displacement", MapKind::Height},  {"height", MapKind::Height},
    {"heightmap", MapKind::Height},     {"disp", MapKind::Height},
    {"bump", MapKind::Height},          {"h", MapKind::Height},
    {"emissive", MapKind::Emissive},    {"emission", MapKind::Emissive},
    {"occlusionroughnessmetallic", MapKind::Packed}, {"orm", MapKind::Packed},
    {"arm", MapKind::Packed}};

} // namespace

std::string simplified(std::string_view name) {
    std::string result;
    for (const char c : lowerCase(std::string(name))) {
        if (static_cast<unsigned char>(c) >= 128 || std::isalnum(static_cast<unsigned char>(c))) {
            result += c;
        }
    }
    return result;
}

TextureFile classifyTexture(const std::filesystem::path& path) {
    std::string stem = lowerCase(pathToUtf8(path.stem()));
    // Skips sizes such as "_4k" and "_2048" at the end.
    const auto isSize = [](std::string_view word) {
        if (word.ends_with('k')) {
            word.remove_suffix(1);
            return !word.empty() && word.size() <= 2 && word.find_first_not_of("0123456789") == std::string_view::npos;
        }
        return word == "512" || word == "1024" || word == "2048" || word == "4096" || word == "8192";
    };
    constexpr std::string_view kSeparators = "_-. ";
    while (true) {
        const std::size_t separator = stem.find_last_of(kSeparators);
        if (separator == std::string::npos || !isSize(std::string_view(stem).substr(separator + 1))) {
            break;
        }
        stem.resize(separator);
    }
    // The longest suffix wins. Short ones only count as separate words.
    TextureFile image{path, simplified(stem), MapKind::Unknown};
    const std::string whole = image.set;
    const std::size_t separator = stem.find_last_of(kSeparators);
    const std::string lastWord = simplified(separator == std::string::npos ? stem : stem.substr(separator + 1));
    std::size_t longest = 0;
    for (const MapSuffix& suffix : kSuffixes) {
        const bool matches = suffix.text.size() >= 5 ? whole.ends_with(suffix.text) : lastWord == suffix.text;
        if (matches && suffix.text.size() > longest) {
            longest = suffix.text.size();
            image.kind = suffix.kind;
        }
    }
    image.set.resize(whole.size() - longest);
    if (image.kind == MapKind::Unknown) {
        // Some authors put the kind first, as in "normal_map_wood".
        for (const MapSuffix& prefix : {MapSuffix{"normalmap", MapKind::Normal}, MapSuffix{"normal", MapKind::Normal},
                                        MapSuffix{"diffuse", MapKind::Color}, MapSuffix{"albedo", MapKind::Color},
                                        MapSuffix{"texture", MapKind::Color}}) {
            if (whole.starts_with(prefix.text)) {
                image.kind = prefix.kind;
                image.set = whole.substr(prefix.text.size());
                break;
            }
        }
    }
    return image;
}

bool isImageFile(const std::filesystem::path& path) {
    const std::string extension = lowerCaseExtension(path);
    for (const std::string_view known : {".png", ".jpg", ".jpeg", ".tga", ".bmp", ".psd"}) {
        if (extension == known) {
            return true;
        }
    }
    return false;
}

bool hasInvertedGreen(std::string_view fileName) {
    const std::string name = simplified(fileName);
    return name.find("directx") != std::string::npos || name.find("normaldx") != std::string::npos ||
           name.find("nordx") != std::string::npos;
}

void invert(TextureData& texture, std::size_t firstChannel, std::size_t channels) {
    for (std::size_t pixel = 0; pixel < texture.pixels.size(); pixel += 4) {
        for (std::size_t channel = firstChannel; channel < firstChannel + channels; ++channel) {
            texture.pixels[pixel + channel] = static_cast<std::uint8_t>(255 - texture.pixels[pixel + channel]);
        }
    }
}

std::uint8_t redAt(const TextureData& texture, std::uint32_t x, std::uint32_t y, const TextureData& grid) {
    const std::size_t column = std::size_t{x} * texture.width / grid.width;
    const std::size_t row = std::size_t{y} * texture.height / grid.height;
    return texture.pixels[(row * texture.width + column) * 4];
}

} // namespace engine

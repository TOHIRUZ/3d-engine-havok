#include "scene/SceneFile.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace engine {
namespace {

using Json = nlohmann::ordered_json;

constexpr const char* kFormat = "engine-scene";
constexpr int kVersion = 2;
constexpr std::pair<Shape, const char*> kShapes[] = {
    {Shape::Box, "box"}, {Shape::Sphere, "sphere"}, {Shape::Cylinder, "cylinder"}, {Shape::Model, "model"}};

constexpr const char* kGroundNames[] = {"grass", "soil", "sand", "rock"};

Json toJson(const glm::vec3& v) { return Json::array({v.x, v.y, v.z}); }

glm::vec3 readVec3(const Json& parent, const char* key, const glm::vec3& fallback) {
    if (!parent.contains(key)) {
        return fallback;
    }
    const auto values = parent.at(key).get<std::array<float, 3>>();
    return {values[0], values[1], values[2]};
}

glm::quat readRotation(const Json& parent) {
    if (!parent.contains("rotation")) {
        return {1.0f, 0.0f, 0.0f, 0.0f};
    }
    const auto v = parent.at("rotation").get<std::array<float, 4>>();
    const glm::quat rotation(v[3], v[0], v[1], v[2]);
    if (glm::length(rotation) < 1e-6f) {
        throw std::runtime_error("вращение объекта не может быть нулевым");
    }
    // Files written by saveScene hold unit quaternions, which must come back unchanged.
    return std::abs(glm::length(rotation) - 1.0f) < 1e-5f ? rotation : glm::normalize(rotation);
}

Shape readShape(const std::string& name) {
    for (const auto& [shape, shapeName] : kShapes) {
        if (name == shapeName) {
            return shape;
        }
    }
    throw std::runtime_error("неизвестная форма объекта: " + name);
}

const char* shapeName(Shape shape) {
    for (const auto& [candidate, name] : kShapes) {
        if (candidate == shape) {
            return name;
        }
    }
    throw std::logic_error("Shape has no file name");
}

// Scenes may come from other people and must not reach outside of the engine's folder.
std::string readAssetPath(const Json& parent, const char* key, const std::string& fallback) {
    const std::string text = parent.value(key, fallback);
    const std::filesystem::path path = pathFromUtf8(text).lexically_normal();
    if (!text.empty() && (path.is_absolute() || path.has_root_path() || *path.begin() == "..")) {
        throw std::runtime_error("недопустимый путь к файлу: " + text);
    }
    return text;
}

Entity readEntity(const Json& json) {
    Entity entity;
    entity.name = json.value("name", "");
    entity.shape = readShape(json.at("shape").get<std::string>());
    if (entity.shape == Shape::Model) {
        entity.model = readAssetPath(json, "model", "");
        if (entity.model.empty()) {
            throw std::runtime_error("у модели не указан файл");
        }
    }
    entity.position = readVec3(json, "position", entity.position);
    entity.rotation = readRotation(json);
    // Assigned first so that resize() has nothing to reconcile and only enforces the limits.
    entity.size = glm::max(readVec3(json, "size", entity.size), glm::vec3(0.01f));
    resize(entity, entity.size);

    const Json material = json.value("material", Json::object());
    entity.material.baseColor = glm::clamp(readVec3(material, "color", entity.material.baseColor), 0.0f, 1.0f);
    entity.material.roughness = std::clamp(material.value("roughness", entity.material.roughness), 0.0f, 1.0f);
    entity.material.metallic = std::clamp(material.value("metallic", entity.material.metallic), 0.0f, 1.0f);
    entity.material.grid = material.value("grid", false);
    entity.material.maps = readAssetPath(material, "maps", "");
    entity.material.mapScale = std::clamp(material.value("mapScale", entity.material.mapScale), 0.01f, 100.0f);
    entity.material.relief = std::clamp(material.value("relief", entity.material.relief), 0.0f, 4.0f);

    const Json physics = json.value("physics", Json::object());
    entity.dynamic = physics.value("dynamic", false);
    entity.density = std::clamp(physics.value("density", entity.density), 1.0f, 100000.0f);
    entity.friction = std::clamp(physics.value("friction", entity.friction), 0.0f, 2.0f);
    entity.restitution = std::clamp(physics.value("restitution", entity.restitution), 0.0f, 1.0f);
    return entity;
}

// Version 1 placed the sun by angles, colored it by hand and had no automatic exposure.
Sun sunFromVersion1(const Json& json) {
    const float azimuth = json.value("azimuth", 52.0f);
    const float elevation = std::clamp(json.value("elevation", 53.0f), 1.0f, 90.0f);
    const glm::vec3 oldDefault(1.0f, 0.865f, 0.69f);
    Sun sun;
    sun.color = readVec3(json, "color", oldDefault);
    if (glm::distance(sun.color, oldDefault) < 1e-3f) {
        sun.color = glm::vec3(1.0f); // The atmosphere colors the light now.
    }
    sun.intensity = json.value("intensity", 5.2f) * 1.25f;
    // Finds the morning hour with this elevation; higher than noon becomes noon.
    float early = 0.0f;
    float late = 12.0f;
    for (int i = 0; i < 24; ++i) {
        sun.time = (early + late) * 0.5f;
        (directionToSun(sun).y < std::sin(glm::radians(elevation)) ? early : late) = sun.time;
    }
    const glm::vec3 direction = directionToSun(sun);
    sun.heading = std::remainder(azimuth - glm::degrees(std::atan2(direction.x, direction.z)), 360.0f);
    return sun;
}

// Heights are stored in steps of 1/64 metre as text, two bytes each, because a list of numbers
// would make the file many times larger.
constexpr float kHeightSteps = 64.0f;
constexpr float kLowestHeight = -512.0f;
constexpr std::string_view kBase64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string encodeHeights(const std::vector<float>& heights) {
    std::vector<std::uint8_t> bytes;
    bytes.reserve(heights.size() * 2 + 2);
    for (const float height : heights) {
        const auto value =
            static_cast<std::uint32_t>(std::clamp(std::round((height - kLowestHeight) * kHeightSteps), 0.0f, 65535.0f));
        bytes.push_back(static_cast<std::uint8_t>(value & 255u));
        bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    }
    const std::size_t used = bytes.size();
    bytes.resize((used + 2) / 3 * 3, 0);
    std::string text;
    text.reserve(bytes.size() / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        const std::uint32_t group = static_cast<std::uint32_t>(bytes[i]) << 16 |
                                    static_cast<std::uint32_t>(bytes[i + 1]) << 8 | bytes[i + 2];
        for (int shift = 18; shift >= 0; shift -= 6) {
            text.push_back(kBase64[group >> shift & 63u]);
        }
    }
    // Padding marks the bytes that were added.
    for (std::size_t i = 0; i < bytes.size() - used; ++i) {
        text[text.size() - 1 - i] = '=';
    }
    return text;
}

std::vector<float> decodeHeights(const std::string& text) {
    const std::size_t count = static_cast<std::size_t>(Terrain::kSamples) * Terrain::kSamples;
    std::vector<float> heights;
    heights.reserve(count);
    std::uint32_t bits = 0;
    int available = 0;
    for (const char c : text) {
        const std::size_t value = kBase64.find(c);
        if (value == std::string_view::npos) {
            break;
        }
        bits = bits << 6 | static_cast<std::uint32_t>(value);
        available += 6;
        if (available >= 16) {
            available -= 16;
            const std::uint32_t pair = bits >> available & 0xffffu;
            const std::uint32_t steps = pair >> 8 | (pair & 255u) << 8;
            heights.push_back(static_cast<float>(steps) / kHeightSteps + kLowestHeight);
        }
    }
    if (heights.size() != count) {
        throw std::runtime_error("рельеф повреждён");
    }
    return heights;
}

Landscape readLandscape(const Json& json) {
    Landscape landscape;
    landscape.sea = json.value("sea", landscape.sea);
    landscape.seaLevel = std::clamp(json.value("seaLevel", landscape.seaLevel), -400.0f, 600.0f);
    landscape.grass = std::clamp(json.value("grass", landscape.grass), 0.0f, 1.0f);
    landscape.plantDensity = std::clamp(json.value("plants", landscape.plantDensity), 0.0f, 1.0f);
    const Json ground = json.value("ground", Json::object());
    for (std::size_t i = 0; i < landscape.ground.size(); ++i) {
        landscape.ground[i] = readAssetPath(ground, kGroundNames[i], landscape.ground[i]);
    }
    if (json.contains("heights")) {
        Terrain terrain;
        terrain.spacing = std::clamp(json.value("spacing", terrain.spacing), 0.25f, 16.0f);
        terrain.heights = decodeHeights(json.at("heights").get<std::string>());
        landscape.terrain = std::make_shared<const Terrain>(std::move(terrain));
    }
    return landscape;
}

Sun readSun(const Json& json) {
    Sun sun;
    sun.time = std::clamp(json.value("time", sun.time), 0.0f, 24.0f);
    sun.heading = json.value("heading", sun.heading);
    sun.color = readVec3(json, "color", sun.color);
    sun.intensity = json.value("intensity", sun.intensity);
    return sun;
}

} // namespace

std::string sceneToJson(const Scene& scene) {
    Json objects = Json::array();
    for (const Entity& entity : scene.entities) {
        Json object{{"name", entity.name},
                    {"shape", shapeName(entity.shape)},
                    {"position", toJson(entity.position)},
                    {"rotation", {entity.rotation.x, entity.rotation.y, entity.rotation.z, entity.rotation.w}},
                    {"size", toJson(entity.size)},
                    {"material",
                     {{"color", toJson(entity.material.baseColor)},
                      {"roughness", entity.material.roughness},
                      {"metallic", entity.material.metallic},
                      {"grid", entity.material.grid}}},
                    {"physics",
                     {{"dynamic", entity.dynamic},
                      {"density", entity.density},
                      {"friction", entity.friction},
                      {"restitution", entity.restitution}}}};
        if (!entity.material.maps.empty()) {
            object["material"]["maps"] = entity.material.maps;
            object["material"]["mapScale"] = entity.material.mapScale;
            object["material"]["relief"] = entity.material.relief;
        }
        if (entity.shape == Shape::Model) {
            object["model"] = entity.model;
        }
        objects.push_back(std::move(object));
    }
    Json root{{"format", kFormat},
                    {"version", kVersion},
                    {"sun",
                     {{"time", scene.sun.time},
                      {"heading", scene.sun.heading},
                      {"color", toJson(scene.sun.color)},
                      {"intensity", scene.sun.intensity}}},
                    {"visibility", scene.visibility},
                    {"clouds", scene.clouds},
                    {"exposure", scene.exposure},
                    {"objects", std::move(objects)}};
    const Landscape& landscape = scene.landscape;
    if (landscape.terrain || landscape.sea) {
        root["landscape"] = {{"sea", landscape.sea},
                             {"seaLevel", landscape.seaLevel},
                             {"grass", landscape.grass},
                             {"plants", landscape.plantDensity}};
        for (std::size_t i = 0; i < landscape.ground.size(); ++i) {
            root["landscape"]["ground"][kGroundNames[i]] = landscape.ground[i];
        }
        if (landscape.terrain) {
            root["landscape"]["spacing"] = landscape.terrain->spacing;
            root["landscape"]["heights"] = encodeHeights(landscape.terrain->heights);
        }
    }
    // Replaces invalid UTF-8 in names instead of failing to save.
    return root.dump(2, ' ', false, Json::error_handler_t::replace) + "\n";
}

Scene sceneFromJson(std::string_view text) {
    try {
        const Json root = Json::parse(text);
        if (root.value("format", "") != kFormat) {
            throw std::runtime_error("это не файл сцены");
        }
        const int version = root.value("version", 0);
        if (version > kVersion) {
            throw std::runtime_error("файл создан более новой версией редактора");
        }
        Scene scene;
        const Json sun = root.value("sun", Json::object());
        scene.sun = version == 1 ? sunFromVersion1(sun) : readSun(sun);
        scene.sun.color = glm::clamp(scene.sun.color, 0.0f, 1.0f);
        scene.sun.intensity = std::max(scene.sun.intensity, 0.0f);
        scene.visibility = std::clamp(root.value("visibility", scene.visibility), 10.0f, 1.0e6f);
        scene.clouds = std::clamp(root.value("clouds", scene.clouds), 0.0f, 1.0f);
        const float exposure = version == 1 ? root.value("exposure", 0.65f) / 0.65f : root.value("exposure", 1.0f);
        scene.exposure = std::max(exposure, 0.0f);
        if (root.contains("landscape")) {
            scene.landscape = readLandscape(root.at("landscape"));
        }
        for (const Json& object : root.at("objects")) {
            scene.add(readEntity(object));
        }
        growPlants(scene);
        return scene;
    } catch (const nlohmann::json::exception& error) {
        throw std::runtime_error(std::string("файл сцены повреждён: ") + error.what());
    }
}

void saveScene(const Scene& scene, const std::filesystem::path& path) {
    const std::string failure = "Не удалось сохранить " + pathToUtf8(path);
    try {
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }
        // Writing next to the old file and swapping keeps it intact if anything goes wrong.
        std::filesystem::path temporary = path;
        temporary += ".tmp";
        {
            std::ofstream stream(temporary, std::ios::binary);
            stream << sceneToJson(scene);
            stream.close();
            if (!stream) {
                throw std::runtime_error(failure);
            }
        }
        std::filesystem::rename(temporary, path);
    } catch (const std::filesystem::filesystem_error&) {
        throw std::runtime_error(failure);
    }
}

Scene loadScene(const std::filesystem::path& path) {
    const std::vector<char> text = readFile(path);
    try {
        return sceneFromJson({text.data(), text.size()});
    } catch (const std::runtime_error& error) {
        throw std::runtime_error("Не удалось открыть " + pathToUtf8(path) + ": " + error.what());
    }
}

} // namespace engine

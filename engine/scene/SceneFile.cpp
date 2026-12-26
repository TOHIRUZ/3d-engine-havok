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

Entity readEntity(const Json& json) {
    Entity entity;
    entity.name = json.value("name", "");
    entity.shape = readShape(json.at("shape").get<std::string>());
    if (entity.shape == Shape::Model) {
        entity.model = json.at("model").get<std::string>();
        // Scenes may come from other people and must not reach outside of the engine's folder.
        const std::filesystem::path path = pathFromUtf8(entity.model).lexically_normal();
        if (path.empty() || path.is_absolute() || path.has_root_path() || *path.begin() == "..") {
            throw std::runtime_error("недопустимый путь к модели: " + entity.model);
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
        if (entity.shape == Shape::Model) {
            object["model"] = entity.model;
        }
        objects.push_back(std::move(object));
    }
    const Json root{{"format", kFormat},
                    {"version", kVersion},
                    {"sun",
                     {{"time", scene.sun.time},
                      {"heading", scene.sun.heading},
                      {"color", toJson(scene.sun.color)},
                      {"intensity", scene.sun.intensity}}},
                    {"visibility", scene.visibility},
                    {"exposure", scene.exposure},
                    {"objects", std::move(objects)}};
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
        const float exposure = version == 1 ? root.value("exposure", 0.65f) / 0.65f : root.value("exposure", 1.0f);
        scene.exposure = std::max(exposure, 0.0f);
        for (const Json& object : root.at("objects")) {
            scene.add(readEntity(object));
        }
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

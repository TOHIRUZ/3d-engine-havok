#include "scene/SceneFile.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace engine {
namespace {

using Json = nlohmann::ordered_json;

constexpr const char* kFormat = "engine-scene";
constexpr int kVersion = 1;
constexpr std::pair<Shape, const char*> kShapes[] = {
    {Shape::Box, "box"}, {Shape::Sphere, "sphere"}, {Shape::Cylinder, "cylinder"}};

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

} // namespace

std::string sceneToJson(const Scene& scene) {
    Json objects = Json::array();
    for (const Entity& entity : scene.entities) {
        objects.push_back(
            {{"name", entity.name},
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
               {"restitution", entity.restitution}}}});
    }
    const Json root{{"format", kFormat},
                    {"version", kVersion},
                    {"sun",
                     {{"azimuth", scene.sun.azimuth},
                      {"elevation", scene.sun.elevation},
                      {"color", toJson(scene.sun.color)},
                      {"intensity", scene.sun.intensity}}},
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
        if (root.value("version", 0) > kVersion) {
            throw std::runtime_error("файл создан более новой версией редактора");
        }
        Scene scene;
        const Json sun = root.value("sun", Json::object());
        scene.sun.azimuth = sun.value("azimuth", scene.sun.azimuth);
        scene.sun.elevation = std::clamp(sun.value("elevation", scene.sun.elevation), 1.0f, 90.0f);
        scene.sun.color = glm::clamp(readVec3(sun, "color", scene.sun.color), 0.0f, 1.0f);
        scene.sun.intensity = std::max(sun.value("intensity", scene.sun.intensity), 0.0f);
        scene.exposure = std::max(root.value("exposure", scene.exposure), 0.0f);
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
    std::ifstream stream(path, std::ios::binary);
    std::stringstream text;
    text << stream.rdbuf();
    if (!stream) {
        throw std::runtime_error("Не удалось прочитать " + pathToUtf8(path));
    }
    try {
        return sceneFromJson(text.str());
    } catch (const std::runtime_error& error) {
        throw std::runtime_error("Не удалось открыть " + pathToUtf8(path) + ": " + error.what());
    }
}

std::filesystem::path pathFromUtf8(std::string_view text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::string pathToUtf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

} // namespace engine

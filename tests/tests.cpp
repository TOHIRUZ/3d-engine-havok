#include "assets/SurfaceMaps.h"
#include "assets/TextureFiles.h"
#include "core/FixedTimestep.h"
#include "core/Path.h"
#include "core/History.h"
#include "physics/PhysicsWorld.h"
#include "renderer/Atmosphere.h"
#include "renderer/Mesh.h"
#include "scene/Camera.h"
#include "scene/DemoScene.h"
#include "scene/SceneFile.h"
#include "scene/SceneRuntime.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

using namespace engine;

namespace {

int failures = 0;

#define CHECK(condition)                                                                    \
    do {                                                                                    \
        if (!(condition)) {                                                                 \
            ++failures;                                                                     \
            std::cerr << __FILE__ << ":" << __LINE__ << ": failed: " << #condition << "\n"; \
        }                                                                                   \
    } while (false)

bool near(float a, float b, float tolerance) { return std::abs(a - b) <= tolerance; }

constexpr float kStep = 1.0f / 60.0f;

void addFloor(PhysicsWorld& world) {
    BodyDesc floor;
    floor.shape = BoxShape{{50, 0.5f, 50}};
    floor.position = {0, -0.5f, 0};
    floor.motion = BodyMotion::Static;
    world.createBody(floor);
}

void boxFallsAndComesToRest() {
    const auto world = createPhysicsWorld();
    addFloor(*world);
    BodyDesc desc;
    desc.position = {1, 5, 2};
    const BodyId box = world->createBody(desc);
    for (int i = 0; i < 30; ++i) {
        world->step(kStep);
    }
    // Half a second of free fall: 5 - g t^2 / 2.
    CHECK(near(world->transform(box).position.y, 3.77f, 0.1f));
    CHECK(near(world->linearVelocity(box).y, -4.9f, 0.1f));
    for (int i = 0; i < 300; ++i) {
        world->step(kStep);
    }
    const glm::vec3 position = world->transform(box).position;
    CHECK(near(position.x, 1.0f, 0.02f));
    CHECK(near(position.y, 0.5f, 0.03f));
    CHECK(near(position.z, 2.0f, 0.02f));
    CHECK(!world->isActive(box));
}

void stackStaysStanding() {
    const auto world = createPhysicsWorld();
    addFloor(*world);
    BodyId top;
    for (int i = 0; i < 8; ++i) {
        BodyDesc desc;
        desc.position = {0, 0.5f + static_cast<float>(i), 0};
        top = world->createBody(desc);
    }
    for (int i = 0; i < 300; ++i) {
        world->step(kStep);
    }
    CHECK(near(world->transform(top).position.y, 7.5f, 0.2f));
}

void fastBodyDoesNotPassThroughThinWall() {
    const auto world = createPhysicsWorld({.gravity = glm::vec3(0.0f)});
    BodyDesc wall;
    wall.shape = BoxShape{{0.05f, 5, 5}};
    wall.motion = BodyMotion::Static;
    world->createBody(wall);
    BodyDesc bullet;
    bullet.shape = SphereShape{0.1f};
    bullet.position = {-3.3f, 0, 0};
    bullet.linearVelocity = {200, 0, 0};
    bullet.fastMoving = true;
    const BodyId id = world->createBody(bullet);
    for (int i = 0; i < 30; ++i) {
        world->step(kStep);
    }
    CHECK(world->transform(id).position.x < 0.0f);
}

void worldsAndBodiesAreIndependent() {
    const auto first = createPhysicsWorld();
    {
        const auto second = createPhysicsWorld();
        second->createBody({});
        second->step(kStep);
    }
    // Destroying one world must not tear down what the other still uses.
    const BodyId removed = first->createBody({});
    const BodyId kept = first->createBody({.position = glm::vec3(5, 0, 0)});
    first->destroyBody(removed);
    first->step(kStep);
    CHECK(near(first->transform(kept).position.x, 5.0f, 1e-4f));
}

void fullWorldIsReported() {
    const auto world = createPhysicsWorld({.maxBodies = 2});
    world->createBody({});
    world->createBody({});
    bool thrown = false;
    try {
        world->createBody({});
    } catch (const std::runtime_error&) {
        thrown = true;
    }
    CHECK(thrown);
}

void timestepSplitsFramesIntoSteps() {
    FixedTimestep timestep(0.01, 4);
    CHECK(timestep.advance(0.005) == 0);
    CHECK(near(timestep.alpha(), 0.5f, 1e-4f));
    CHECK(timestep.advance(0.02) == 2);
    CHECK(near(timestep.alpha(), 0.5f, 1e-4f));
    CHECK(timestep.advance(10.0) == 4); // A stall is capped and its remainder dropped.
    CHECK(timestep.advance(0.0) == 0);

    FixedTimestep steady(1.0 / 60.0);
    int steps = 0;
    for (int i = 0; i < 600; ++i) {
        steps += steady.advance(1.0 / 60.0);
    }
    CHECK(steps == 600);
}

void cameraProjectsWithReversedDepth() {
    Camera camera;
    camera.position = {1, 2, 3};
    camera.yaw = 0.7f;
    camera.pitch = 0.3f;
    const glm::mat4 viewProjection = camera.projection(16.0f / 9.0f) * camera.view();
    const auto project = [&](const glm::vec3& point) {
        const glm::vec4 clip = viewProjection * glm::vec4(point, 1.0f);
        return glm::vec3(clip) / clip.w;
    };
    const glm::vec3 atNear = project(camera.position + camera.forward() * camera.nearPlane);
    CHECK(near(atNear.x, 0.0f, 1e-3f) && near(atNear.y, 0.0f, 1e-3f) && near(atNear.z, 1.0f, 1e-3f));
    CHECK(project(camera.position + camera.forward() * 10000.0f).z < 1e-4f);
    const glm::vec3 ahead = camera.position + camera.forward() * 10.0f;
    CHECK(project(ahead + camera.right()).x > 0.0f);
    CHECK(project(ahead + camera.up()).y < 0.0f); // Up on screen is negative Y in Vulkan.
}

void meshesFaceOutwards() {
    for (const MeshData& mesh : {makeCube(), makeSphere(), makeCylinder()}) {
        CHECK(!mesh.indices.empty() && mesh.indices.size() % 3 == 0);
        bool outwards = true;
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            const glm::vec3 a = mesh.vertices.at(mesh.indices[i]).position;
            const glm::vec3 b = mesh.vertices.at(mesh.indices[i + 1]).position;
            const glm::vec3 c = mesh.vertices.at(mesh.indices[i + 2]).position;
            outwards = outwards && glm::dot(glm::cross(b - a, c - a), a + b + c) > 0.0f;
        }
        CHECK(outwards);
    }
}

void historyUndoesAndRedoes() {
    History<int> history(1, 3);
    CHECK(!history.canUndo() && !history.canRedo());
    history.track(1);
    CHECK(!history.canUndo());
    history.track(2);
    history.track(3);
    CHECK(history.undo() == 2);
    CHECK(history.undo() == 1);
    CHECK(history.undo() == 1);
    CHECK(history.redo() == 2);
    history.track(4); // Editing after an undo drops the undone state 3.
    CHECK(!history.canRedo());
    CHECK(history.undo() == 2);
    history.redo();
    history.track(5); // The limit of three drops the oldest state.
    history.undo();
    history.undo();
    CHECK(!history.canUndo() && history.redo() == 4);
}

void sceneSurvivesSaving() {
    const Scene scene = makeDemoScene();
    CHECK(sceneFromJson(sceneToJson(scene)) == scene);
    Scene edited = scene;
    edited.remove(edited.add({}));
    CHECK(edited == scene);
    edited.sun.time = 20;
    CHECK(!(edited == scene));
    edited.landscape.sea = true;
    edited.landscape.ground[1] = "materials/gravel";
    CHECK(sceneFromJson(sceneToJson(edited)) == edited);

    const auto path = std::filesystem::temp_directory_path() / pathFromUtf8("Проверка сцены.json");
    saveScene(scene, path);
    saveScene(scene, path); // Replacing an existing file must work as well.
    CHECK(loadScene(path) == scene);
    std::filesystem::remove(path);
}

void badSceneFilesAreRejected() {
    const auto rejected = [](const char* text) {
        try {
            sceneFromJson(text);
            return false;
        } catch (const std::runtime_error&) {
            return true;
        }
    };
    CHECK(rejected(""));
    CHECK(rejected("[]"));
    CHECK(rejected("{}"));
    CHECK(rejected(R"({"format":"engine-scene","version":99,"objects":[]})"));
    CHECK(rejected(R"({"format":"engine-scene","version":1,"objects":[{"shape":"torus"}]})"));
    CHECK(rejected(R"({"format":"engine-scene","version":1,"objects":[{"shape":"box","position":"here"}]})"));
    CHECK(rejected(R"({"format":"engine-scene","version":1,"objects":[{"shape":"box","rotation":[0,0,0,0]}]})"));
    CHECK(rejected(R"({"format":"engine-scene","version":2,"objects":[{"shape":"model","model":"../secret.glb"}]})"));
    CHECK(rejected(R"({"format":"engine-scene","version":2,"objects":[{"shape":"box","material":{"maps":"/etc"}}]})"));
    CHECK(rejected(R"({"format":"engine-scene","version":2,"objects":[],"landscape":{"ground":{"sand":"../x"}}})"));
    // Missing values fall back to defaults and impossible ones are limited.
    const Scene scene =
        sceneFromJson(R"({"format":"engine-scene","version":1,"objects":[{"shape":"box","size":[-1,0,2]}]})");
    CHECK(scene.entities.size() == 1 && scene.entities[0].size == glm::vec3(0.01f, 0.01f, 2.0f));
}

void raycastFindsNearestEntity() {
    ModelLibrary models;
    Scene scene;
    Entity entity;
    entity.position = {0, 0, -10};
    const auto far = scene.add(entity);
    entity.shape = Shape::Sphere;
    entity.position = {0, 0, -5};
    entity.size = glm::vec3(2.0f);
    const auto sphere = scene.add(entity);
    const auto hit = raycast(scene, models, {}, {0, 0, -1});
    CHECK(hit && hit->entity == sphere && near(hit->distance, 4.0f, 1e-4f));
    CHECK(!raycast(scene, models, {}, {0, 0, 1}));
    CHECK(raycast(scene, models, {0, 0, -5}, {0, 0, -1})->entity == far); // Starts inside the sphere.

    Scene cylinders;
    entity.shape = Shape::Cylinder;
    entity.position = {0, 0, 0};
    entity.size = {2, 4, 2};
    cylinders.add(entity);
    CHECK(near(raycast(cylinders, models, {5, 0, 0}, {-1, 0, 0})->distance, 4.0f, 1e-4f));
    CHECK(near(raycast(cylinders, models, {0.5f, 10, 0}, {0, -1, 0})->distance, 8.0f, 1e-4f));
    CHECK(!raycast(cylinders, models, {0.9f, 10, 0.9f}, {0, -1, 0})); // Inside the bounding box only.

    Scene rotated;
    entity.shape = Shape::Box;
    entity.size = {1, 1, 10};
    entity.rotation = glm::angleAxis(glm::radians(90.0f), glm::vec3(0, 1, 0));
    rotated.add(entity);
    CHECK(near(raycast(rotated, models, {4, 0, 5}, {0, 0, -1})->distance, 4.5f, 1e-4f));
}

void resizeKeepsShapesValid() {
    Entity sphere;
    sphere.shape = Shape::Sphere;
    resize(sphere, {1, 3, 1});
    CHECK(sphere.size == glm::vec3(3.0f));
    Entity cylinder;
    cylinder.shape = Shape::Cylinder;
    resize(cylinder, {1, 5, 2});
    CHECK(cylinder.size == glm::vec3(2, 5, 2));
    Entity box;
    resize(box, {0, -2, 3});
    CHECK(box.size == glm::vec3(0.01f, 2, 3));
}

void gameLeavesSceneUntouched() {
    Scene scene = makeEmptyScene();
    Entity barrel;
    barrel.shape = Shape::Cylinder;
    barrel.size = {1, 2, 1};
    barrel.position = {0, 5, 0};
    barrel.dynamic = true;
    scene.add(barrel);
    const Scene before = scene;
    ModelLibrary models;
    SceneRuntime game(scene, models);
    for (int i = 0; i < 300; ++i) {
        game.update(1.0 / 60.0);
    }
    CHECK(near(game.transform(1).position.y, 1.0f, 0.03f)); // Landed standing.
    CHECK(near(game.transform(0).position.y, -0.5f, 0.0f));
    CHECK(scene == before);
}

void oldScenesKeepTheirSun() {
    const Scene scene = sceneFromJson(
        R"({"format":"engine-scene","version":1,"sun":{"azimuth":52,"elevation":30},"exposure":0.65,"objects":[]})");
    const glm::vec3 direction = directionToSun(scene.sun);
    CHECK(near(glm::degrees(std::asin(direction.y)), 30.0f, 0.1f));
    CHECK(near(glm::degrees(std::atan2(direction.x, direction.z)), 52.0f, 0.1f));
    CHECK(near(scene.exposure, 1.0f, 1e-5f));
    CHECK(scene.sun.color == glm::vec3(1.0f));
}

void sunFollowsTheTime() {
    const auto at = [](float time) { return directionToSun({.time = time}); };
    CHECK(at(12).y > at(9).y && at(9).y > at(6).y && at(0).y < -0.3f);
    CHECK(at(8).x > 0.0f && at(16).x < 0.0f); // Rises in the east.
    CHECK(near(glm::distance(at(0), at(24)), 0.0f, 1e-5f));
    // Light gets redder and weaker towards sunset.
    const glm::vec3 noon = atmosphereTransmittance(at(12));
    const glm::vec3 evening = atmosphereTransmittance(glm::normalize(glm::vec3(1, 0.05f, 0)));
    CHECK(evening.r < noon.r && evening.b / evening.r < 0.5f * noon.b / noon.r);
    CHECK(atmosphereTransmittance(at(0)) == glm::vec3(0.0f));
}

const std::string kModels = MODELS_DIR "/";

void modelsAreLoaded() {
    const Model model = loadModel(kModels + "Lantern.glb");
    CHECK(!model.parts.empty() && !model.textures.empty() && !model.hullPoints.empty());
    glm::vec3 low(1e9f);
    glm::vec3 high(-1e9f);
    for (const ModelPart& part : model.parts) {
        for (const Vertex& vertex : part.mesh.vertices) {
            low = glm::min(low, vertex.position);
            high = glm::max(high, vertex.position);
        }
    }
    CHECK(glm::distance(low, glm::vec3(-0.5f)) < 1e-3f && glm::distance(high, glm::vec3(0.5f)) < 1e-3f);

    ModelLibrary models;
    const Model* first = models.find(kModels + "Lantern.glb");
    CHECK(first && models.find(kModels + "Lantern.glb") == first);
    models.forget(kModels + "Lantern.glb");
    CHECK(models.find(kModels + "Lantern.glb") != first);
    CHECK(!models.find("missing.glb"));

    const auto folder = std::filesystem::temp_directory_path() / pathFromUtf8("Проверка моделей");
    const auto imported = importModel(kModels + "BoomBox.glb", folder);
    importModel(kModels + "BoomBox.glb", folder); // Importing again replaces the file.
    CHECK(!loadModel(imported).parts.empty());
    std::filesystem::remove(imported);
    std::filesystem::remove(folder);
}

void writeFile(const std::filesystem::path& path, const std::string& content) {
    std::ofstream(path, std::ios::binary) << content;
}

// A 2x2 image of one color.
std::string bitmap(int red, int green, int blue) {
    std::string file("BM\x46\0\0\0\0\0\0\0\x36\0\0\0\x28\0\0\0\2\0\0\0\2\0\0\0\1\0\x18\0", 30);
    file.resize(54, '\0');
    for (int row = 0; row < 2; ++row) {
        for (int column = 0; column < 2; ++column) {
            file += {static_cast<char>(blue), static_cast<char>(green), static_cast<char>(red)};
        }
        file += std::string(2, '\0');
    }
    return file;
}

void texturesAreFoundByName() {
    const auto folder = std::filesystem::temp_directory_path() / pathFromUtf8("Проверка OBJ");
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder / "source" / "maps");
    const auto source = folder / "source";
    // One material names a file on its author's computer, the other only shares its name with files.
    writeFile(source / "house.obj",
              "mtllib house.mtl\nv 0 0 0\nv 4 0 0\nv 4 2 0\nv 0 2 0\nvt 0 0\nvt 1 0\nvt 1 1\nvt 0 1\n"
              "usemtl Wall\nf 1/1 2/2 3/3 4/4\nusemtl Roof\nf 1/1 2/2 3/3\n");
    writeFile(source / "house.mtl", "newmtl Wall\nKd 0.5 0.5 0.5\nmap_Kd C:\\work\\Wall_BaseColor.bmp\nnewmtl Roof\nKd 1 1 1\n");
    writeFile(source / "maps" / "Wall_BaseColor.bmp", bitmap(200, 10, 10));
    writeFile(source / "maps" / "Wall_Roughness_2k.bmp", bitmap(60, 60, 60));
    writeFile(source / "maps" / "Wall_Normal.bmp", bitmap(128, 128, 255));
    writeFile(source / "maps" / "house_Roof_Color.bmp", bitmap(10, 200, 10));
    writeFile(source / "maps" / "Fence_Color.bmp", bitmap(1, 1, 1));

    const auto check = [](const Model& model) {
        CHECK(model.parts.size() == 2 && near(model.size.x, 4.0f, 1e-4f) && near(model.size.y, 2.0f, 1e-4f));
        const auto pixel = [&model](const std::optional<std::uint32_t>& texture, std::size_t channel) {
            return texture ? static_cast<int>(model.textures.at(*texture).pixels.at(channel)) : -1;
        };
        for (const ModelPart& part : model.parts) {
            const bool wall = part.mesh.indices.size() == 6;
            CHECK(pixel(part.material.baseColorTexture, wall ? 0 : 1) == 200);
            CHECK(part.material.baseColor == glm::vec4(1.0f));
            CHECK(part.material.normalTexture.has_value() == wall);
            CHECK(pixel(part.material.metallicRoughnessTexture, 1) == (wall ? 60 : -1));
            CHECK(part.material.metallic == 0.0f);
        }
        // The first corner of the wall is at the bottom left of the texture.
        for (const Vertex& vertex : model.parts[0].mesh.vertices) {
            CHECK((vertex.position.y < 0.0f) == (vertex.uv.y > 0.5f));
        }
    };
    check(loadModel(source / "house.obj"));
    // The copy has to work without the original.
    const auto imported = importModel(source / "house.obj", folder / "models");
    std::filesystem::remove_all(source);
    check(loadModel(imported));
    std::filesystem::remove_all(folder);
}

void modelsTakePartInTheGame() {
    ModelLibrary models;
    Scene scene = makeEmptyScene();
    Entity entity;
    entity.shape = Shape::Model;
    entity.model = kModels + "Lantern.glb";
    entity.size = models.load(entity.model).size;
    const float height = entity.size.y;
    entity.position = {0, height * 0.5f + 0.5f, 0};
    entity.dynamic = true;
    scene.add(entity);
    entity.position.x = 100;
    entity.dynamic = false;
    const auto fixed = scene.add(entity);
    entity.model = "missing.glb"; // Behaves as a box.
    entity.position.x = 200;
    scene.add(entity);

    SceneRuntime game(scene, models);
    for (int i = 0; i < 240; ++i) {
        game.update(1.0 / 60.0);
    }
    CHECK(near(game.transform(1).position.y, height * 0.5f, 0.05f)); // Stands on the floor.
    CHECK(game.transform(2).position.x == 100.0f);

    // The lamp hangs from an arm, so a corner of the box around it is empty.
    const glm::vec3 above = glm::vec3(100, height + 5, 0);
    const auto hit = raycast(scene, models, above, {0, -1, 0});
    CHECK(hit && hit->entity == fixed);
    const glm::vec3 corner = above + glm::vec3(entity.size.x, 0, entity.size.z) * 0.49f;
    CHECK(raycast(scene, models, corner, {0, -1, 0})->entity != fixed);

    const glm::vec3 before = entity.size;
    resize(entity, {before.x, before.y * 2.0f, before.z});
    CHECK(glm::distance(entity.size, before * 2.0f) < 1e-3f);
}

// An uncompressed TGA image of one color.
void writeImage(const std::filesystem::path& path, std::array<std::uint8_t, 3> rgb, std::uint8_t size = 4) {
    std::ofstream stream(path, std::ios::binary);
    const std::array<std::uint8_t, 18> header{0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, size, 0, size, 0, 24, 0};
    stream.write(reinterpret_cast<const char*>(header.data()), header.size());
    for (int i = 0; i < size * size; ++i) {
        stream.put(static_cast<char>(rgb[2])).put(static_cast<char>(rgb[1])).put(static_cast<char>(rgb[0]));
    }
}

void mapsAreRecognizedByName() {
    const auto kind = [](const char* name) { return classifyTexture(name).kind; };
    CHECK(kind("Rock030_2K-JPG_Color.jpg") == MapKind::Color);
    CHECK(kind("Rock030_2K-JPG_NormalGL.jpg") == MapKind::Normal);
    CHECK(kind("Rock030_2K-JPG_AmbientOcclusion.jpg") == MapKind::Occlusion);
    CHECK(kind("Rock030_2K-JPG_Displacement.jpg") == MapKind::Height);
    CHECK(classifyTexture("Rock030_2K-JPG_Color.jpg").set == classifyTexture("Rock030_2K-JPG_Roughness.jpg").set);
    CHECK(kind("red_brick_03_diff_1k.jpg") == MapKind::Color);
    CHECK(kind("red_brick_03_nor_gl_1k.jpg") == MapKind::Normal);
    CHECK(kind("red_brick_03_arm_1k.jpg") == MapKind::Packed);
    CHECK(kind("red_brick_03_disp_1k.png") == MapKind::Height);
    CHECK(classifyTexture("red_brick_03_diff_1k.jpg").set == classifyTexture("red_brick_03_nor_gl_1k.jpg").set);
    CHECK(kind("preview.jpg") == MapKind::Unknown);
    CHECK(hasInvertedGreen("Rock030_NormalDX.jpg") && hasInvertedGreen("brick_nor_dx_1k.jpg"));
    CHECK(!hasInvertedGreen("Rock030_NormalGL.jpg"));
}

void materialsAreImported() {
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "engine-material-test";
    std::filesystem::remove_all(root);
    const std::filesystem::path source = root / "source";
    std::filesystem::create_directories(source);
    writeImage(source / "Wall_Color.tga", {255, 0, 0});
    writeImage(source / "Wall_NormalDX.tga", {128, 28, 255});
    writeImage(source / "Wall_Roughness.tga", {100, 100, 100}, 8);
    writeImage(source / "Wall_Metalness.tga", {50, 50, 50}, 2);
    writeImage(source / "Other_Color.tga", {0, 255, 0});
    CHECK(isMaterialFolder(source));
    CHECK(!isMaterialFolder(root));

    // All files of one material, dropped at once, give one material.
    const std::vector<std::filesystem::path> dropped{source / "Wall_Roughness.tga", source / "Wall_Color.tga"};
    const auto imported = importMaterials(dropped, root / "materials");
    CHECK(imported.size() == 1);
    CHECK(!std::filesystem::exists(imported.at(0) / "Other_Color.tga"));

    const SurfaceMaps maps = loadSurfaceMaps(imported.at(0));
    CHECK(maps.color.width == 4 && maps.color.srgb && !maps.hasHeight);
    CHECK(near(maps.averageColor.r, 1.0f, 1e-3f) && near(maps.averageColor.g, 0.0f, 1e-3f));
    CHECK(maps.normal && maps.normal->pixels[1] == 227); // Turned to point up.
    CHECK(maps.surface.width == 8); // As large as the largest of its parts.
    CHECK(maps.surface.pixels[0] == 255 && maps.surface.pixels[1] == 100 && maps.surface.pixels[2] == 50);

    // A second import must not replace the first.
    const auto again = importMaterials(std::vector<std::filesystem::path>{source / "Wall_Color.tga"}, root / "materials");
    CHECK(again.size() == 1 && again.at(0) != imported.at(0));

    bool rejected = false;
    try {
        importMaterials(std::vector<std::filesystem::path>{root}, root / "materials");
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    CHECK(rejected);
    std::filesystem::remove_all(root);
}

void suppliedMaterialsAreComplete() {
    int count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(MATERIALS_DIR)) {
        if (!entry.is_directory()) {
            continue;
        }
        ++count;
        const SurfaceMaps maps = loadSurfaceMaps(entry.path());
        const MaterialInfo info = loadMaterialInfo(entry.path());
        CHECK(maps.normal && maps.hasHeight && maps.color.width >= 1024);
        CHECK(!info.name.empty() && info.size > 0.1f && info.depth > 0.0f && info.depth < info.size * 0.2f);
    }
    CHECK(count >= 4);
    for (const std::string& folder : kDefaultGround) {
        CHECK(isMaterialFolder(std::filesystem::path(MATERIALS_DIR).parent_path() / folder));
    }
}

} // namespace

void walkerFollowsTheGround() {
    const auto world = createPhysicsWorld();
    addFloor(*world);
    BodyDesc step;
    step.shape = BoxShape{{2, 0.15f, 2}};
    step.position = {0, 0.15f, 4};
    step.motion = BodyMotion::Static;
    world->createBody(step);
    const auto walker = world->createWalker({0, 1, 0});
    const auto walk = [&](int steps, const glm::vec2& velocity, bool jump) {
        for (int i = 0; i < steps; ++i) {
            world->step(kStep);
            walker->step(kStep, velocity, jump && i == 0, -100.0f);
        }
    };
    walk(60, {0, 0}, false);
    CHECK(walker->onGround());
    CHECK(near(walker->position().y, 0.0f, 0.05f));
    walk(60, {0, 4}, false);
    CHECK(near(walker->position().z, 4.0f, 0.3f));
    CHECK(near(walker->position().y, 0.3f, 0.05f)); // Climbed the step.
    walk(15, {0, 0}, true);
    CHECK(walker->position().y > 0.9f);
}

void lightThingsFloat() {
    const auto world = createPhysicsWorld();
    world->setWaterLevel(10.0f);
    BodyDesc wood;
    wood.position = {0, 12, 0};
    wood.density = 400;
    BodyDesc stone = wood;
    stone.position = {5, 12, 0};
    stone.density = 2500;
    const BodyId floating = world->createBody(wood);
    const BodyId sinking = world->createBody(stone);
    for (int i = 0; i < 600; ++i) {
        world->step(kStep);
    }
    // A cube with 40 % of the density of water has 40 % of its height below the surface.
    CHECK(near(world->transform(floating).position.y, 10.1f, 0.2f));
    CHECK(world->transform(sinking).position.y < 0.0f);
}

void landscapeHoldsThings() {
    Scene scene = makeIslandScene();
    const Terrain& terrain = *scene.landscape.terrain;
    CHECK(terrain.height(0, terrain.halfSize()) < scene.landscape.seaLevel);
    CHECK(!scene.landscape.plants->empty());
    for (const Plant& plant : *scene.landscape.plants) {
        CHECK(near(plant.position.y, terrain.height(plant.position.x, plant.position.z), 1e-3f));
    }
    const glm::vec3 above(13.0f, 300.0f, 37.0f);
    const auto distance = terrain.raycast(above, {0, -1, 0});
    CHECK(distance && near(300.0f - *distance, terrain.height(above.x, above.z), 0.01f));

    // Physics uses the same surface as the picture.
    ModelLibrary models;
    scene.entities.clear();
    scene.landscape.plants.reset();
    Entity ball;
    ball.shape = Shape::Box;
    ball.dynamic = true;
    ball.friction = 2.0f;
    ball.position = {-2.0f, terrain.height(-2.0f, 0.0f) + 0.6f, 0.0f};
    scene.add(ball);
    SceneRuntime game(scene, models);
    for (int i = 0; i < 30; ++i) {
        game.update(kStep);
    }
    const glm::vec3 position = game.transform(0).position;
    CHECK(near(position.y - terrain.height(position.x, position.z), 0.55f, 0.25f));

    const Scene restored = sceneFromJson(sceneToJson(scene));
    CHECK(near(restored.landscape.terrain->height(13, 37), terrain.height(13, 37), 0.02f));
    CHECK(restored == sceneFromJson(sceneToJson(restored)));
}

void brushesShapeTheGround() {
    Terrain terrain;
    sculpt(terrain, Brush::Raise, {10, 10}, 20, 5, 0);
    CHECK(near(terrain.height(10, 10), 5.0f, 0.2f));
    CHECK(terrain.height(40, 10) == 0.0f);
    sculpt(terrain, Brush::Flatten, {10, 10}, 20, 1, 2);
    CHECK(near(terrain.height(10, 10), 2.0f, 0.2f));
    sculpt(terrain, Brush::Lower, {-500, 505}, 40, 3, 0); // Reaches over the edge.
    CHECK(terrain.height(-500, 505) < -2.0f);
}

int main() {
    mapsAreRecognizedByName();
    materialsAreImported();
    suppliedMaterialsAreComplete();
    oldScenesKeepTheirSun();
    sunFollowsTheTime();
    modelsAreLoaded();
    texturesAreFoundByName();
    modelsTakePartInTheGame();
    historyUndoesAndRedoes();
    walkerFollowsTheGround();
    lightThingsFloat();
    landscapeHoldsThings();
    brushesShapeTheGround();
    sceneSurvivesSaving();
    badSceneFilesAreRejected();
    raycastFindsNearestEntity();
    resizeKeepsShapesValid();
    gameLeavesSceneUntouched();
    boxFallsAndComesToRest();
    stackStaysStanding();
    fastBodyDoesNotPassThroughThinWall();
    worldsAndBodiesAreIndependent();
    fullWorldIsReported();
    timestepSplitsFramesIntoSteps();
    cameraProjectsWithReversedDepth();
    meshesFaceOutwards();
    if (failures == 0) {
        std::cout << "All tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}

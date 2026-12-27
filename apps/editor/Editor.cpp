#include "Editor.h"

#include "assets/SurfaceMaps.h"
#include "assets/TextureFiles.h"
#include "core/Log.h"
#include "scene/DemoScene.h"
#include "scene/SceneFile.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <imgui_internal.h> // DockBuilder
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <iterator>
#include <stdexcept>
#include <utility>

using namespace engine;

namespace {

constexpr const char* kObjectsPanel = "Объекты";
constexpr const char* kPropertiesPanel = "Свойства";
constexpr const char* kEnvironmentPanel = "Окружение";
constexpr const char* kLandscapePanel = "Ландшафт";
constexpr const char* kOpenDialog = "Открыть сцену";
constexpr const char* kSaveDialog = "Сохранить сцену";
constexpr const char* kUnsavedDialog = "Несохранённые изменения";
constexpr const char* kErrorDialog = "Ошибка";

const std::filesystem::path kSceneFolder = "scenes";
const std::filesystem::path kModelFolder = "models";
const std::filesystem::path kMaterialFolder = "materials";

const char* displayName(Shape shape) {
    switch (shape) {
    case Shape::Box: return "Ящик";
    case Shape::Sphere: return "Шар";
    case Shape::Cylinder: return "Цилиндр";
    case Shape::Model: return "Модель";
    }
    return "";
}

// How scenes refer to a file or folder. Forward slashes work on every system.
std::string assetKey(const std::filesystem::path& path) {
    std::string key = pathToUtf8(path);
    std::replace(key.begin(), key.end(), '\\', '/');
    return key;
}

// Colors are edited as they look on screen and stored as linear light.
bool editColor(const char* label, glm::vec3& linear) {
    glm::vec3 shown = glm::pow(linear, glm::vec3(1.0f / 2.2f));
    if (!ImGui::ColorEdit3(label, glm::value_ptr(shown), ImGuiColorEditFlags_Float)) {
        return false;
    }
    linear = glm::pow(glm::max(shown, glm::vec3(0.0f)), glm::vec3(2.2f));
    return true;
}

void beginDialog(const char* name) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    ImGui::OpenPopup(name);
}

} // namespace

Editor::Editor(Window& window, Renderer& renderer)
    : window_(window),
      renderer_(renderer),
      sceneRenderer_(renderer, models_),
      scene_(makeDemoScene()),
      savedScene_(scene_),
      history_(scene_),
      camera_(makeStartCamera(scene_)) {}

// --- Frame -----------------------------------------------------------------------------------

void Editor::frame(double frameTime) {
    if (window_.shouldClose()) {
        window_.cancelClose();
        whenSaved([this] { finished_ = true; });
    }

    renderer_.beginUi();
    ImGuizmo::BeginFrame();
    handleShortcuts();
    importDroppedFiles();
    drawMenuBar();
    drawDockSpace();
    ImGui::BeginDisabled(game_ != nullptr);
    drawObjectsPanel();
    drawPropertiesPanel();
    drawEnvironmentPanel();
    drawLandscapePanel();
    ImGui::EndDisabled();
    drawViewport(frameTime);
    drawDialogs();

    // Dragging a slider or a handle becomes a single undo step when it is released.
    if (!game_ && !ImGui::IsAnyItemActive() && !ImGuizmo::IsUsing() && !brushing_) {
        // Trees make room for what was built between them.
        std::vector<Entity> built;
        std::copy_if(scene_.entities.begin(), scene_.entities.end(), std::back_inserter(built),
                     [](const Entity& entity) { return !entity.dynamic; });
        if (scene_.landscape.terrain && built != built_) {
            growPlants(scene_);
        }
        built_ = std::move(built);
        history_.track(scene_);
    }
    updateTitle();

    if (game_) {
        game_->update(frameTime);
        if (game_->walking()) {
            camera_.position = game_->eyePosition();
        }
        game_->draw(sceneRenderer_);
    } else {
        sceneRenderer_.draw(scene_);
    }
    sceneRenderer_.draw(scene_.landscape, camera_.position, static_cast<float>(ImGui::GetTime()));
    renderer_.render(camera_, scene_.lighting(), view_);
}

void Editor::handleShortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) || cameraController_.looking()) {
        return;
    }
    const auto pressed = [](ImGuiKeyChord chord) { return ImGui::IsKeyChordPressed(chord); };
    if (pressed(ImGuiKey_F5)) {
        game_ ? stopGame() : startGame();
        return;
    }
    if (game_) {
        if (pressed(ImGuiKey_Escape)) {
            stopGame();
        } else if (pressed(ImGuiKey_F)) {
            game_->walking() ? game_->stopWalking() : game_->startWalking(camera_.position);
        }
        return;
    }
    if (ImGui::IsAnyItemActive() || ImGuizmo::IsUsing()) {
        return;
    }
    if (pressed(ImGuiMod_Ctrl | ImGuiKey_N)) {
        whenSaved([this] { replaceScene(makeEmptyScene(), {}); });
    } else if (pressed(ImGuiMod_Ctrl | ImGuiKey_O)) {
        whenSaved([this] { requestOpen(); });
    } else if (pressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
        save();
    } else if (pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) {
        requestSaveAs();
    } else if (pressed(ImGuiMod_Ctrl | ImGuiKey_Z)) {
        restore(history_.undo());
    } else if (pressed(ImGuiMod_Ctrl | ImGuiKey_Y) || pressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) {
        restore(history_.redo());
    } else if (pressed(ImGuiMod_Ctrl | ImGuiKey_D)) {
        duplicateSelected();
    } else if (pressed(ImGuiKey_Delete)) {
        deleteSelected();
    } else if (pressed(ImGuiKey_F)) {
        focusSelected();
    } else if (pressed(ImGuiKey_W)) {
        gizmoOperation_ = ImGuizmo::TRANSLATE;
    } else if (pressed(ImGuiKey_E)) {
        gizmoOperation_ = ImGuizmo::ROTATE;
    } else if (pressed(ImGuiKey_R)) {
        gizmoOperation_ = ImGuizmo::SCALE;
    } else if (pressed(ImGuiKey_Escape)) {
        brush_.reset();
        select(0);
    }
}

void Editor::updateTitle() {
    const std::string name = path_.empty() ? "Новая сцена" : pathToUtf8(path_.stem());
    std::string title = (modified() ? "* " : "") + name + (game_ ? " — игра" : "") + " — редактор";
    if (title != title_) {
        title_ = std::move(title);
        window_.setTitle(title_);
    }
}

// --- Game ------------------------------------------------------------------------------------

void Editor::startGame() {
    game_ = std::make_unique<SceneRuntime>(scene_, models_);
    if (scene_.landscape.terrain) {
        game_->startWalking(camera_.position);
    }
}
void Editor::stopGame() { game_.reset(); }

// --- Editing ---------------------------------------------------------------------------------

void Editor::addEntity(Shape shape) {
    Entity entity;
    entity.shape = shape;
    entity.name = std::string(displayName(shape)) + " " + std::to_string(scene_.nextId);
    entity.dynamic = true;
    placeInView(std::move(entity));
}

void Editor::addModel(const std::filesystem::path& path) {
    try {
        Entity entity;
        entity.shape = Shape::Model;
        entity.model = assetKey(path);
        entity.name = pathToUtf8(path.stem()) + " " + std::to_string(scene_.nextId);
        entity.material.baseColor = glm::vec3(1.0f);
        entity.size = models_.load(entity.model).size;
        // Files made in other units than metres would come out as specks or giants.
        const float largest = std::max({entity.size.x, entity.size.y, entity.size.z});
        if (largest < 0.05f || largest > 200.0f) {
            entity.size *= 2.0f / largest;
        }
        placeInView(std::move(entity));
    } catch (const std::exception& error) {
        showError(error);
    }
}

void Editor::importDroppedFiles() {
    const std::vector<std::filesystem::path> files = window_.takeDroppedFiles();
    if (game_ || files.empty()) {
        return;
    }
    try {
        std::vector<std::filesystem::path> maps;
        std::error_code ignored;
        for (const std::filesystem::path& file : files) {
            if (isImageFile(file) || std::filesystem::is_directory(file, ignored)) {
                maps.push_back(file);
                continue;
            }
            if (!isModelFile(file)) {
                throw std::runtime_error("Не удалось добавить " + pathToUtf8(file.filename()) +
                                         ": поддерживаются модели .fbx, .obj, .glb и .gltf и текстуры .jpg, .png, .tga и .bmp. "
                                         "Архив с текстурами сначала распакуйте.");
            }
            const std::filesystem::path imported = importModel(file, kModelFolder);
            models_.forget(assetKey(imported)); // The file may have replaced an older one.
            addModel(imported);
        }
        for (const std::filesystem::path& folder : importMaterials(maps, kMaterialFolder)) {
            useMaterial(folder);
        }
    } catch (const std::exception& error) {
        showError(error);
    }
}

void Editor::useMaterial(const std::filesystem::path& folder) {
    materials_.clear(); // Looked up again when the list is shown.
    Entity* const chosen = scene_.find(selected_);
    if (chosen) {
        chosen->material.maps = assetKey(folder);
        chosen->material.baseColor = glm::vec3(1.0f);
        return;
    }
    Entity sample;
    sample.name = loadMaterialInfo(folder).name;
    sample.size = glm::vec3(2.0f);
    sample.material.maps = assetKey(folder);
    sample.material.baseColor = glm::vec3(1.0f);
    placeInView(std::move(sample));
    select(0); // So that several materials dropped at once get a sample each.
}

void Editor::findMaterials() {
    materials_.clear();
    std::error_code ignored; // A missing folder simply means that there are no materials yet.
    for (const auto& entry : std::filesystem::directory_iterator(kMaterialFolder, ignored)) {
        if (entry.is_directory(ignored) && isMaterialFolder(entry.path())) {
            try {
                materials_.push_back({loadMaterialInfo(entry.path()).name, assetKey(entry.path())});
            } catch (const std::exception& error) {
                logError(error.what());
            }
        }
    }
    std::sort(materials_.begin(), materials_.end(),
              [](const MaterialChoice& a, const MaterialChoice& b) { return a.name < b.name; });
}

void Editor::placeInView(Entity entity) {
    // Stands on whatever is in the middle of the view, or floats in front of the camera.
    constexpr float kFarthest = 40.0f;
    const glm::vec3 direction = camera_.forward();
    const auto hit = raycast(scene_, models_, camera_.position, direction);
    if (hit && hit->distance < kFarthest) {
        entity.position = camera_.position + direction * hit->distance + glm::vec3(0, entity.size.y * 0.5f, 0);
    } else {
        entity.position = camera_.position + direction * 10.0f;
    }
    select(scene_.add(std::move(entity)));
}

void Editor::duplicateSelected() {
    if (const Entity* source = scene_.find(selected_)) {
        Entity copy = *source;
        copy.position.x += copy.size.x;
        select(scene_.add(std::move(copy)));
    }
}

void Editor::deleteSelected() {
    scene_.remove(selected_);
    select(0);
}

void Editor::focusSelected() {
    if (const Entity* entity = scene_.find(selected_)) {
        const float radius = glm::clamp(glm::length(entity->size) * 0.5f, 0.3f, 60.0f);
        camera_.position = entity->position - camera_.forward() * (radius * 2.8f);
    }
}

void Editor::restore(const Scene& scene) {
    scene_ = scene;
    if (!scene_.find(selected_)) {
        select(0);
    }
}

// --- Files -----------------------------------------------------------------------------------

void Editor::open(const std::filesystem::path& path) { replaceScene(loadScene(path), path); }

void Editor::replaceScene(Scene scene, std::filesystem::path path) {
    stopGame();
    scene_ = std::move(scene);
    savedScene_ = scene_;
    history_ = History<Scene>(scene_);
    path_ = std::move(path);
    select(0);
    camera_ = makeStartCamera(scene_);
}

void Editor::whenSaved(std::function<void()> action) {
    if (modified()) {
        afterSaving_ = std::move(action);
        requestedDialog_ = Dialog::Unsaved;
    } else {
        action();
    }
}

void Editor::requestOpen() {
    sceneFiles_.clear();
    std::error_code ignored; // A missing folder simply means that there are no scenes yet.
    for (const auto& entry : std::filesystem::directory_iterator(kSceneFolder, ignored)) {
        if (entry.path().extension() == ".json") {
            sceneFiles_.push_back(entry.path());
        }
    }
    std::sort(sceneFiles_.begin(), sceneFiles_.end());
    requestedDialog_ = Dialog::Open;
}

void Editor::requestSaveAs() {
    saveName_ = path_.empty() ? "Моя сцена" : pathToUtf8(path_.stem());
    requestedDialog_ = Dialog::SaveAs;
}

bool Editor::save() {
    if (path_.empty()) {
        requestSaveAs();
        return false;
    }
    return saveTo(path_);
}

bool Editor::saveTo(const std::filesystem::path& path) {
    try {
        saveScene(scene_, path);
    } catch (const std::exception& error) {
        showError(error);
        return false;
    }
    path_ = path;
    savedScene_ = scene_;
    if (afterSaving_) {
        std::exchange(afterSaving_, nullptr)();
    }
    return true;
}

void Editor::showError(const std::exception& error) {
    errorText_ = error.what();
    afterSaving_ = nullptr;
    requestedDialog_ = Dialog::Error;
}

// --- Interface -------------------------------------------------------------------------------

void Editor::drawMenuBar() {
    if (!ImGui::BeginMainMenuBar()) {
        return;
    }
    const bool editing = !game_;
    if (ImGui::BeginMenu("Файл", editing)) {
        if (ImGui::MenuItem("Новая сцена", "Ctrl+N")) {
            whenSaved([this] { replaceScene(makeEmptyScene(), {}); });
        }
        if (ImGui::MenuItem("Открыть...", "Ctrl+O")) {
            whenSaved([this] { requestOpen(); });
        }
        if (ImGui::MenuItem("Открыть остров")) {
            whenSaved([this] { replaceScene(makeIslandScene(), {}); });
        }
        if (ImGui::MenuItem("Открыть демо-сцену")) {
            whenSaved([this] { replaceScene(makeDemoScene(), {}); });
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Сохранить", "Ctrl+S")) {
            save();
        }
        if (ImGui::MenuItem("Сохранить как...", "Ctrl+Shift+S")) {
            requestSaveAs();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Выход")) {
            window_.requestClose();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Правка", editing)) {
        const bool hasSelection = scene_.find(selected_) != nullptr;
        if (ImGui::MenuItem("Отменить", "Ctrl+Z", false, history_.canUndo())) {
            restore(history_.undo());
        }
        if (ImGui::MenuItem("Повторить", "Ctrl+Y", false, history_.canRedo())) {
            restore(history_.redo());
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Дублировать", "Ctrl+D", false, hasSelection)) {
            duplicateSelected();
        }
        if (ImGui::MenuItem("Удалить", "Delete", false, hasSelection)) {
            deleteSelected();
        }
        if (ImGui::MenuItem("Показать в кадре", "F", false, hasSelection)) {
            focusSelected();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Добавить", editing)) {
        for (const Shape shape : {Shape::Box, Shape::Sphere, Shape::Cylinder}) {
            if (ImGui::MenuItem(displayName(shape))) {
                addEntity(shape);
            }
        }
        if (ImGui::BeginMenu("Модель")) {
            drawModelMenu();
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Вид")) {
        if (ImGui::MenuItem("Расставить панели заново")) {
            resetLayout_ = true;
        }
        if (ImGui::MenuItem("Глобальное освещение", nullptr, &globalIllumination_)) {
            renderer_.setGlobalIllumination(globalIllumination_);
        }
        ImGui::EndMenu();
    }

    const char* label = game_ ? "Стоп (F5)" : "Играть (F5)";
    const float width = ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) * 0.5f);
    ImGui::PushStyleColor(ImGuiCol_Button, game_ ? ImVec4(0.65f, 0.18f, 0.15f, 1) : ImVec4(0.15f, 0.48f, 0.22f, 1));
    if (ImGui::SmallButton(label)) {
        game_ ? stopGame() : startGame();
    }
    ImGui::PopStyleColor();
    ImGui::EndMainMenuBar();
}

void Editor::drawDockSpace() {
    const ImGuiID dockSpace = ImGui::GetID("EditorDockSpace");
    // The saved layout wins; this one is for the first start.
    if (resetLayout_ || !ImGui::DockBuilderGetNode(dockSpace)) {
        resetLayout_ = false;
        ImGui::DockBuilderRemoveNode(dockSpace);
        ImGui::DockBuilderAddNode(dockSpace, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockSpace, ImGui::GetMainViewport()->WorkSize);
        ImGuiID center = dockSpace;
        ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.23f, nullptr, &center);
        const ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.2f, nullptr, &center);
        const ImGuiID rightBottom = ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.3f, nullptr, &right);
        ImGui::DockBuilderDockWindow(kObjectsPanel, left);
        ImGui::DockBuilderDockWindow(kLandscapePanel, right);
        ImGui::DockBuilderDockWindow(kPropertiesPanel, right);
        ImGui::DockBuilderDockWindow(kEnvironmentPanel, rightBottom);
        ImGui::DockBuilderFinish(dockSpace);
    }
    ImGui::DockSpaceOverViewport(dockSpace, nullptr,
                                 ImGuiDockNodeFlags_PassthruCentralNode | ImGuiDockNodeFlags_NoDockingOverCentralNode);
}

void Editor::drawViewport(double frameTime) {
    const ImGuiDockNode* center = ImGui::DockBuilderGetCentralNode(ImGui::GetID("EditorDockSpace"));
    if (!center) {
        return;
    }
    const ImVec2 position = center->Pos;
    const ImVec2 size = center->Size;
    const ImGuiIO& io = ImGui::GetIO();
    view_ = {static_cast<int>(position.x * io.DisplayFramebufferScale.x),
             static_cast<int>(position.y * io.DisplayFramebufferScale.y),
             std::max(static_cast<int>(size.x * io.DisplayFramebufferScale.x), 1),
             std::max(static_cast<int>(size.y * io.DisplayFramebufferScale.y), 1)};

    // An invisible window over the 3D view, so that Dear ImGui decides who gets the mouse.
    ImGui::SetNextWindowPos(position);
    ImGui::SetNextWindowSize(size);
    ImGui::Begin("##viewport", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoDocking |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    const bool hovered = ImGui::IsWindowHovered();

    if (game_ && game_->walking()) {
        window_.captureCursor(true);
        lookAround(camera_, window_);
        game_->walk(walkingVelocity(camera_, window_), window_.wasPressed(Key::Space));
    } else {
        cameraController_.update(camera_, window_, static_cast<float>(frameTime), {hovered, false});
    }

    if (game_) {
        if ((hovered || game_->walking()) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            game_->shootBall(camera_.position, camera_.forward());
        }
    } else {
        drawSelectionOutline(position, size);
        if (!brush_) {
            drawGizmo(position, size);
        }
    }

    const float margin = ImGui::GetFontSize() * 0.6f;
    ImGui::SetCursorPos({margin, margin});
    ImGui::BeginGroup();
    if (!game_) {
        const auto toggle = [](const char* label, bool active) {
            ImGui::PushStyleColor(ImGuiCol_Button,
                                  ImGui::GetStyleColorVec4(active ? ImGuiCol_HeaderActive : ImGuiCol_FrameBg));
            const bool clicked = ImGui::Button(label);
            ImGui::PopStyleColor();
            ImGui::SameLine();
            return clicked;
        };
        if (toggle("Двигать (W)", gizmoOperation_ == ImGuizmo::TRANSLATE)) {
            gizmoOperation_ = ImGuizmo::TRANSLATE;
        }
        if (toggle("Вращать (E)", gizmoOperation_ == ImGuizmo::ROTATE)) {
            gizmoOperation_ = ImGuizmo::ROTATE;
        }
        if (toggle("Размер (R)", gizmoOperation_ == ImGuizmo::SCALE)) {
            gizmoOperation_ = ImGuizmo::SCALE;
        }
        if (toggle(gizmoMode_ == ImGuizmo::WORLD ? "Оси мира" : "Оси объекта", false)) {
            gizmoMode_ = gizmoMode_ == ImGuizmo::WORLD ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
        }
        ImGui::NewLine();
    }
    ImGui::EndGroup();
    useBrush(position, size, hovered && !ImGui::IsAnyItemHovered(), static_cast<float>(frameTime));
    // After the buttons, so that pressing one does not also pick what is behind it.
    if (!game_ && !brush_ && hovered && !ImGui::IsAnyItemHovered() &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGuizmo::IsOver()) {
        const auto hit = raycast(scene_, models_, camera_.position, mouseDirection(position, size));
        select(hit ? hit->entity : 0);
    }

    // Text with a shadow stays readable over any scene.
    const auto overlayText = [&](const ImVec2& at, const char* text) {
        ImGui::GetWindowDrawList()->AddText({at.x + 1, at.y + 1}, IM_COL32(0, 0, 0, 200), text);
        ImGui::GetWindowDrawList()->AddText(at, IM_COL32(255, 255, 255, 235), text);
    };
    char fps[64];
    std::snprintf(fps, sizeof(fps), "%.0f FPS", io.Framerate);
    overlayText({position.x + size.x - ImGui::CalcTextSize(fps).x - margin, position.y + margin}, fps);
    const char* hint = game_ && game_->walking()
                           ? "WASD: идти   Shift: бежать   Пробел: прыжок   Левая кнопка: выстрел   F: летать   Esc: в редактор"
                       : game_ ? "Правая кнопка мыши + WASD: полёт   Левая кнопка: выстрел   F: идти пешком   Esc: в редактор"
                             : brush_ ? "Правая кнопка мыши + WASD: полёт   Левая кнопка: менять рельеф   Esc: убрать кисть"
                             : "Правая кнопка мыши + WASD: полёт   Щелчок: выбрать   Ctrl при перетаскивании: шаг";
    overlayText({position.x + margin, position.y + size.y - ImGui::GetFontSize() - margin}, hint);
    ImGui::End();
}

void Editor::drawGizmo(const ImVec2& position, const ImVec2& size) {
    Entity* entity = scene_.find(selected_);
    if (!entity) {
        return;
    }
    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(position.x, position.y, size.x, size.y);
    // ImGuizmo expects a conventional projection, unlike the renderer's reversed one.
    const glm::mat4 projection = glm::perspectiveRH_ZO(camera_.verticalFov, size.x / size.y, 0.1f, 1000.0f);
    const glm::mat4 view = camera_.view();
    glm::mat4 matrix = transformMatrix(*entity);

    const float step = gizmoOperation_ == ImGuizmo::ROTATE ? 15.0f : gizmoOperation_ == ImGuizmo::SCALE ? 0.25f : 0.5f;
    const glm::vec3 snap(step);
    ImGuizmo::Enable(!cameraController_.looking());
    if (!ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), gizmoOperation_, gizmoMode_,
                              glm::value_ptr(matrix), nullptr, ImGui::GetIO().KeyCtrl ? glm::value_ptr(snap) : nullptr)) {
        return;
    }
    // Only what the active handle changes is written back, so the rest collects no rounding errors.
    const glm::vec3 scale(glm::length(glm::vec3(matrix[0])), glm::length(glm::vec3(matrix[1])),
                          glm::length(glm::vec3(matrix[2])));
    if (gizmoOperation_ == ImGuizmo::TRANSLATE) {
        entity->position = glm::vec3(matrix[3]);
    } else if (gizmoOperation_ == ImGuizmo::ROTATE) {
        entity->rotation = glm::normalize(glm::quat_cast(glm::mat3(
            glm::vec3(matrix[0]) / scale.x, glm::vec3(matrix[1]) / scale.y, glm::vec3(matrix[2]) / scale.z)));
    } else {
        resize(*entity, scale);
    }
}

void Editor::drawSelectionOutline(const ImVec2& position, const ImVec2& size) {
    const Entity* entity = scene_.find(selected_);
    if (!entity) {
        return;
    }
    const glm::mat4 toView = camera_.view() * transformMatrix(*entity);
    const float focal = size.y * 0.5f / std::tan(camera_.verticalFov * 0.5f);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const auto line = [&](const glm::vec3& from, const glm::vec3& to) {
        glm::vec3 a(toView * glm::vec4(from, 1.0f));
        glm::vec3 b(toView * glm::vec4(to, 1.0f));
        const float nearZ = -camera_.nearPlane;
        if (a.z > nearZ && b.z > nearZ) {
            return;
        }
        // Cuts off the part behind the camera, which has no place on the screen.
        if (a.z > nearZ) {
            a = glm::mix(b, a, (nearZ - b.z) / (a.z - b.z));
        } else if (b.z > nearZ) {
            b = glm::mix(a, b, (nearZ - a.z) / (b.z - a.z));
        }
        const auto toScreen = [&](const glm::vec3& p) {
            return ImVec2(position.x + size.x * 0.5f - p.x / p.z * focal, position.y + size.y * 0.5f + p.y / p.z * focal);
        };
        drawList->AddLine(toScreen(a), toScreen(b), IM_COL32(255, 160, 40, 255), 2.0f);
    };
    const auto circle = [&](const glm::vec3& center, const glm::vec3& u, const glm::vec3& v) {
        constexpr int kSegments = 48;
        glm::vec3 previous = center + u * 0.5f;
        for (int i = 1; i <= kSegments; ++i) {
            const float angle = glm::two_pi<float>() * static_cast<float>(i) / kSegments;
            const glm::vec3 next = center + (u * std::cos(angle) + v * std::sin(angle)) * 0.5f;
            line(previous, next);
            previous = next;
        }
    };
    constexpr glm::vec3 x(1, 0, 0), y(0, 1, 0), z(0, 0, 1);
    switch (entity->shape) {
    case Shape::Box:
    case Shape::Model:
        for (int axis = 0; axis < 3; ++axis) {
            for (int corner = 0; corner < 4; ++corner) {
                glm::vec3 from;
                from[axis] = -0.5f;
                from[(axis + 1) % 3] = (corner & 1) ? 0.5f : -0.5f;
                from[(axis + 2) % 3] = (corner & 2) ? 0.5f : -0.5f;
                glm::vec3 to = from;
                to[axis] = 0.5f;
                line(from, to);
            }
        }
        break;
    case Shape::Sphere:
        circle({}, x, y);
        circle({}, y, z);
        circle({}, z, x);
        break;
    case Shape::Cylinder:
        circle(y * 0.5f, x, z);
        circle(y * -0.5f, x, z);
        for (const glm::vec3& side : {x, -x, z, -z}) {
            line((side + y) * 0.5f, (side - y) * 0.5f);
        }
        break;
    }
}

void Editor::drawObjectsPanel() {
    ImGui::Begin(kObjectsPanel);
    for (const Shape shape : {Shape::Box, Shape::Sphere, Shape::Cylinder}) {
        const std::string label = std::string("+ ") + displayName(shape);
        // Continues the row while there is room.
        const float width = ImGui::CalcTextSize(label.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
        if (shape != Shape::Box) {
            ImGui::SameLine();
            if (ImGui::GetContentRegionAvail().x < width) {
                ImGui::NewLine();
            }
        }
        if (ImGui::Button(label.c_str())) {
            addEntity(shape);
        }
    }
    ImGui::SameLine();
    if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize("+ Модель").x + ImGui::GetStyle().FramePadding.x * 2.0f) {
        ImGui::NewLine();
    }
    if (ImGui::Button("+ Модель")) {
        ImGui::OpenPopup("models");
    }
    if (ImGui::BeginPopup("models")) {
        drawModelMenu();
        ImGui::EndPopup();
    }
    ImGui::Separator();
    ImGui::BeginChild("list");
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(scene_.entities.size()));
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const Entity& entity = scene_.entities[static_cast<std::size_t>(i)];
            ImGui::PushID(static_cast<int>(entity.id));
            const std::string& name = entity.name;
            if (ImGui::Selectable(name.empty() ? "(без имени)" : name.c_str(), entity.id == selected_,
                                  ImGuiSelectableFlags_AllowDoubleClick)) {
                select(entity.id);
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    focusSelected();
                }
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::End();
}

void Editor::drawModelMenu() {
    if (ImGui::IsWindowAppearing()) {
        modelFiles_.clear();
        std::error_code ignored; // A missing folder simply means that there are no models yet.
        for (const auto& entry : std::filesystem::recursive_directory_iterator(kModelFolder, ignored)) {
            if (isModelFile(entry.path())) {
                modelFiles_.push_back(entry.path());
            }
        }
        std::sort(modelFiles_.begin(), modelFiles_.end());
    }
    for (const std::filesystem::path& file : modelFiles_) {
        ImGui::PushID(&file);
        if (ImGui::MenuItem(pathToUtf8(file.stem()).c_str())) {
            addModel(file);
        }
        ImGui::PopID();
    }
    if (!modelFiles_.empty()) {
        ImGui::Separator();
    }
    ImGui::TextDisabled("Свои модели .fbx, .obj, .glb и .gltf перетащите в окно");
}

bool Editor::chooseMaterial(const char* label, std::string& folder, const char* noneName) {
    if (materials_.empty()) {
        findMaterials();
    }
    const auto known = std::find_if(materials_.begin(), materials_.end(),
                                    [&folder](const MaterialChoice& choice) { return choice.folder == folder; });
    const std::string shown = folder.empty()                ? (noneName ? noneName : "Без текстур")
                              : known != materials_.end() ? known->name
                                                          : folder + " (не найден)";
    bool changed = false;
    if (ImGui::BeginCombo(label, shown.c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::IsWindowAppearing()) {
            findMaterials();
        }
        const auto option = [&](const std::string& key, const std::string& name) {
            ImGui::PushID(key.c_str());
            if (ImGui::Selectable(name.c_str(), key == folder) && key != folder) {
                folder = key;
                changed = true;
            }
            ImGui::PopID();
        };
        if (noneName) {
            option("", noneName);
        }
        for (const auto& [name, key] : materials_) {
            option(key, name);
        }
        ImGui::Separator();
        ImGui::TextDisabled("Свои текстуры перетащите в окно папкой");
        ImGui::EndCombo();
    }
    return changed;
}

void Editor::drawMaterial(Entity& entity) {
    Material& material = entity.material;
    const bool isModel = entity.shape == Shape::Model;
    const bool hadMaps = !material.maps.empty();
    if (chooseMaterial("Текстуры", material.maps, isModel ? "Свои, из модели" : "Без текстур") && !hadMaps) {
        material.baseColor = glm::vec3(1.0f); // Shows the colors of the maps as they are.
    }
    editColor(isModel || !material.maps.empty() ? "Оттенок" : "Цвет", material.baseColor);
    if (!material.maps.empty()) {
        ImGui::SliderFloat("Масштаб рисунка", &material.mapScale, 0.1f, 10.0f, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
        ImGui::SliderFloat("Рельеф", &material.relief, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    } else if (!isModel) {
        ImGui::SliderFloat("Шероховатость", &material.roughness, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Металл", &material.metallic, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        ImGui::Checkbox("Сетка 1 м", &material.grid);
    }
}

void Editor::drawPropertiesPanel() {
    ImGui::Begin(kPropertiesPanel);
    Entity* entity = scene_.find(selected_);
    if (!entity) {
        ImGui::TextWrapped("Выберите объект щелчком в сцене или в списке слева.");
        ImGui::End();
        return;
    }
    ImGui::PushID(static_cast<int>(entity->id));
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.52f);
    ImGui::InputText("Имя", &entity->name);
    if (entity->shape == Shape::Model) {
        ImGui::TextWrapped("Модель: %s", entity->model.c_str());
        if (!models_.find(entity->model)) {
            ImGui::TextWrapped("Файл не найден или повреждён, вместо него показан ящик.");
        }
    } else {
        ImGui::Text("Форма: %s", displayName(entity->shape));
    }

    ImGui::SeparatorText("Положение");
    ImGui::DragFloat3("Место, м", glm::value_ptr(entity->position), 0.05f, 0, 0, "%.2f");
    if (entity->rotation != shownRotation_) {
        shownRotation_ = entity->rotation;
        shownAngles_ = glm::degrees(glm::eulerAngles(entity->rotation)) + 0.0f; // Turns -0 into 0.
    }
    if (ImGui::DragFloat3("Поворот, °", glm::value_ptr(shownAngles_), 0.5f, 0, 0, "%.1f")) {
        entity->rotation = glm::normalize(glm::quat(glm::radians(shownAngles_)));
        shownRotation_ = entity->rotation;
    }
    glm::vec3 size = entity->size;
    if (ImGui::DragFloat3("Размер, м", glm::value_ptr(size), 0.02f, 0.01f, 10000.0f, "%.2f",
                          ImGuiSliderFlags_AlwaysClamp)) {
        resize(*entity, size);
    }

    ImGui::SeparatorText("Материал");
    drawMaterial(*entity);

    ImGui::SeparatorText("Физика");
    ImGui::Checkbox("Падает и двигается", &entity->dynamic);
    ImGui::BeginDisabled(!entity->dynamic);
    ImGui::DragFloat("Плотность, кг/м³", &entity->density, 10.0f, 1.0f, 100000.0f, "%.0f",
                     ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
    ImGui::EndDisabled();
    ImGui::SliderFloat("Трение", &entity->friction, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Упругость", &entity->restitution, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);

    ImGui::Separator();
    // Both change the list that `entity` points into, so they come last.
    const bool duplicate = ImGui::Button("Дублировать");
    ImGui::SameLine();
    const bool remove = ImGui::Button("Удалить");
    ImGui::PopItemWidth();
    ImGui::PopID();
    ImGui::End();
    if (duplicate) {
        duplicateSelected();
    } else if (remove) {
        deleteSelected();
    }
}

void Editor::drawEnvironmentPanel() {
    ImGui::Begin(kEnvironmentPanel);
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.52f);
    ImGui::SeparatorText("Время и солнце");
    char clock[16];
    const int minutes = static_cast<int>(std::lround(scene_.sun.time * 60.0f));
    std::snprintf(clock, sizeof(clock), "%02d:%02d", minutes / 60, minutes % 60);
    ImGui::SliderFloat("Время суток", &scene_.sun.time, 0.0f, 24.0f, clock,
                       ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat | ImGuiSliderFlags_NoInput);
    ImGui::SliderFloat("Направление, °", &scene_.sun.heading, -180.0f, 180.0f, "%.0f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Яркость", &scene_.sun.intensity, 0.0f, 15.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
    editColor("Цвет", scene_.sun.color);
    ImGui::SeparatorText("Воздух");
    ImGui::SliderFloat("Видимость, м", &scene_.visibility, 50.0f, 50000.0f, "%.0f",
                       ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
    ImGui::SliderFloat("Облака", &scene_.clouds, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SeparatorText("Камера");
    ImGui::SliderFloat("Экспозиция", &scene_.exposure, 0.05f, 3.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
    ImGui::PopItemWidth();
    ImGui::End();
}

void Editor::drawLandscapePanel() {
    ImGui::Begin(kLandscapePanel);
    ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.52f);
    Landscape& landscape = scene_.landscape;
    const auto newIsland = [&] {
        landscape.sea = true;
        landscape.seaLevel = 0.0f;
        setTerrain(scene_, makeIsland(static_cast<std::uint32_t>(islandSeed_)));
        camera_ = makeStartCamera(scene_); // The old place may be inside a mountain now.
    };
    const auto newPlain = [this] {
        Terrain plain;
        std::fill(plain.heights.begin(), plain.heights.end(), -0.1f); // Just below a floor at zero.
        setTerrain(scene_, std::move(plain));
    };
    if (!landscape.terrain) {
        brush_.reset();
        ImGui::TextWrapped("В этой сцене пока нет ландшафта.");
        if (ImGui::Button("Создать остров")) {
            newIsland();
        }
        if (ImGui::Button("Создать равнину")) {
            newPlain();
        }
    } else {
        ImGui::SeparatorText("Кисть");
        const auto choice = [this](const char* label, std::optional<Brush> brush) {
            if (ImGui::RadioButton(label, brush_ == brush)) {
                brush_ = brush;
            }
        };
        choice("Выключена", std::nullopt);
        choice("Поднять", Brush::Raise);
        choice("Опустить", Brush::Lower);
        choice("Сгладить", Brush::Smooth);
        choice("Выровнять", Brush::Flatten);
        ImGui::SliderFloat("Радиус, м", &brushRadius_, 4.0f, 150.0f, "%.0f",
                           ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
        ImGui::SliderFloat("Сила", &brushStrength_, 0.05f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);

        ImGui::SeparatorText("Природа");
        ImGui::SliderFloat("Трава", &landscape.grass, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        bool changed = ImGui::SliderFloat("Лес и камни", &landscape.plantDensity, 0.0f, 1.0f, "%.2f",
                                          ImGuiSliderFlags_AlwaysClamp);
        changed |= ImGui::Checkbox("Море", &landscape.sea);
        if (landscape.sea) {
            changed |= ImGui::DragFloat("Уровень моря, м", &landscape.seaLevel, 0.05f, -100.0f, 300.0f, "%.1f",
                                        ImGuiSliderFlags_AlwaysClamp);
        }
        if (changed) {
            growPlants(scene_);
        }

        ImGui::SeparatorText("Материалы земли");
        constexpr const char* kLayers[] = {"Трава##слой", "Почва", "Песок", "Скала"};
        for (std::size_t i = 0; i < landscape.ground.size(); ++i) {
            chooseMaterial(kLayers[i], landscape.ground[i], nullptr);
        }

        ImGui::SeparatorText("Новый рельеф");
        if (ImGui::Button("Другой остров")) {
            ++islandSeed_;
            newIsland();
        }
        if (ImGui::Button("Равнина")) {
            newPlain();
        }
        if (ImGui::Button("Удалить ландшафт")) {
            landscape = {};
        }
    }
    ImGui::PopItemWidth();
    ImGui::End();
}

glm::vec3 Editor::mouseDirection(const ImVec2& position, const ImVec2& size) const {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const glm::vec2 ndc((mouse.x - position.x) / size.x * 2.0f - 1.0f, 1.0f - (mouse.y - position.y) / size.y * 2.0f);
    const float tanHalfFov = std::tan(camera_.verticalFov * 0.5f);
    return glm::normalize(camera_.forward() + camera_.right() * (ndc.x * tanHalfFov * size.x / size.y) +
                          camera_.up() * (ndc.y * tanHalfFov));
}

void Editor::useBrush(const ImVec2& position, const ImVec2& size, bool hovered, float frameTime) {
    const bool wasBrushing = std::exchange(brushing_, false);
    if (brush_ && !game_ && scene_.landscape.terrain && !cameraController_.looking() && (hovered || wasBrushing)) {
        const glm::vec3 direction = mouseDirection(position, size);
        if (const auto distance = scene_.landscape.terrain->raycast(camera_.position, direction)) {
            const glm::vec3 center = camera_.position + direction * *distance;

            // The circle follows the ground.
            const glm::mat4 toScreen = camera_.projection(size.x / size.y) * camera_.view();
            ImDrawList* lines = ImGui::GetWindowDrawList();
            std::optional<ImVec2> previous;
            for (int i = 0; i <= 64; ++i) {
                const float angle = static_cast<float>(i) / 64.0f * 6.2831853f;
                glm::vec3 point = center + brushRadius_ * glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
                point.y = scene_.landscape.terrain->height(point.x, point.z) + 0.3f;
                const glm::vec4 clip = toScreen * glm::vec4(point, 1.0f);
                if (clip.w <= camera_.nearPlane) {
                    previous.reset();
                    continue;
                }
                const ImVec2 pixel(position.x + (clip.x / clip.w * 0.5f + 0.5f) * size.x,
                                   position.y + (clip.y / clip.w * 0.5f + 0.5f) * size.y);
                if (previous) {
                    lines->AddLine(*previous, pixel, IM_COL32(255, 190, 60, 255), 2.0f);
                }
                previous = pixel;
            }

            const bool starts = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            if (starts || (wasBrushing && ImGui::IsMouseDown(ImGuiMouseButton_Left))) {
                if (starts) {
                    brushLevel_ = center.y;
                }
                brushing_ = true;
                const bool inMetres = *brush_ == Brush::Raise || *brush_ == Brush::Lower;
                // Large brushes build large hills, in about the same time as small ones build small hills.
                const float speed = brushStrength_ * (inMetres ? brushRadius_ * 0.8f : 10.0f);
                Terrain changed = *scene_.landscape.terrain;
                sculpt(changed, *brush_, {center.x, center.z}, brushRadius_, speed * std::min(frameTime, 0.1f), brushLevel_);
                // Objects stay on the ground when it moves.
                for (Entity& entity : scene_.entities) {
                    const glm::vec3& place = entity.position;
                    if (glm::distance(glm::vec2(place.x, place.z), glm::vec2(center.x, center.z)) < brushRadius_) {
                        entity.position.y +=
                            changed.height(place.x, place.z) - scene_.landscape.terrain->height(place.x, place.z);
                    }
                }
                scene_.landscape.terrain = std::make_shared<const Terrain>(std::move(changed));
            }
        }
    }
    if (wasBrushing && !brushing_) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            brushing_ = true; // The mouse is over the sky for a moment.
        } else {
            growPlants(scene_); // Once per stroke, because it takes a while.
        }
    }
}

void Editor::drawDialogs() {
    switch (std::exchange(requestedDialog_, Dialog::None)) {
    case Dialog::None: break;
    case Dialog::Open: beginDialog(kOpenDialog); break;
    case Dialog::SaveAs: beginDialog(kSaveDialog); break;
    case Dialog::Unsaved: beginDialog(kUnsavedDialog); break;
    case Dialog::Error: beginDialog(kErrorDialog); break;
    }

    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings;
    const float unit = ImGui::GetFontSize();

    if (ImGui::BeginPopupModal(kOpenDialog, nullptr, kFlags)) {
        const std::string folder = pathToUtf8(std::filesystem::absolute(kSceneFolder));
        ImGui::TextDisabled("%s", folder.c_str());
        if (sceneFiles_.empty()) {
            ImGui::TextUnformatted("В этой папке пока нет сцен.");
        } else {
            ImGui::BeginChild("files", {unit * 26, unit * 14}, ImGuiChildFlags_Borders);
            for (const auto& file : sceneFiles_) {
                if (ImGui::Selectable(pathToUtf8(file.stem()).c_str())) {
                    ImGui::CloseCurrentPopup();
                    try {
                        open(file);
                    } catch (const std::exception& error) {
                        showError(error);
                    }
                    break; // open() may have been given an element of a list that has changed.
                }
            }
            ImGui::EndChild();
        }
        if (ImGui::Button("Отмена")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (ImGui::BeginPopupModal(kSaveDialog, nullptr, kFlags)) {
        if (ImGui::IsWindowAppearing()) {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(unit * 20);
        const bool entered = ImGui::InputText("Название", &saveName_, ImGuiInputTextFlags_EnterReturnsTrue);
        const bool valid = !saveName_.empty() && saveName_.find_first_of("\\/:*?\"<>|") == std::string::npos &&
                           saveName_.front() != '.' && saveName_.back() != '.' && saveName_.back() != ' ';
        const std::filesystem::path target = kSceneFolder / pathFromUtf8(saveName_ + ".json");
        std::error_code ignored;
        if (!valid) {
            ImGui::TextUnformatted("В названии нельзя использовать \\ / : * ? \" < > |");
        } else if (target != path_ && std::filesystem::exists(target, ignored)) {
            ImGui::TextUnformatted("Такая сцена уже есть, она будет заменена.");
        }
        ImGui::BeginDisabled(!valid);
        if ((ImGui::Button("Сохранить") || entered) && valid) {
            ImGui::CloseCurrentPopup();
            saveTo(target);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Отмена")) {
            afterSaving_ = nullptr;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (ImGui::BeginPopupModal(kUnsavedDialog, nullptr, kFlags)) {
        ImGui::TextUnformatted("Сохранить изменения в сцене?");
        if (ImGui::Button("Сохранить")) {
            ImGui::CloseCurrentPopup();
            save();
        }
        ImGui::SameLine();
        if (ImGui::Button("Не сохранять")) {
            ImGui::CloseCurrentPopup();
            std::exchange(afterSaving_, nullptr)();
        }
        ImGui::SameLine();
        if (ImGui::Button("Отмена")) {
            ImGui::CloseCurrentPopup();
            afterSaving_ = nullptr;
        }
        ImGui::EndPopup();
    }

    if (ImGui::BeginPopupModal(kErrorDialog, nullptr, kFlags)) {
        ImGui::PushTextWrapPos(unit * 30);
        ImGui::TextUnformatted(errorText_.c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button("Понятно")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

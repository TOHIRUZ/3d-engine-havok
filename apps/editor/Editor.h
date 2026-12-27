#pragma once

#include "core/History.h"
#include "platform/Window.h"
#include "renderer/Renderer.h"
#include "scene/Camera.h"
#include "scene/Scene.h"
#include "scene/SceneRenderer.h"
#include "scene/SceneRuntime.h"

#include <imgui.h>

#include <ImGuizmo.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The scene editor: a 3D view surrounded by panels. Pressing play runs a copy of the scene in the
// same view, and stopping returns to the scene as it was edited.
class Editor {
public:
    Editor(engine::Window& window, engine::Renderer& renderer);

    void open(const std::filesystem::path& path);
    void startGame();
    // Runs one frame: input, interface and drawing.
    void frame(double frameTime);
    bool finished() const { return finished_; }

private:
    // Interface, one function per part of the window.
    void drawMenuBar();
    void drawDockSpace();
    void drawViewport(double frameTime);
    void drawObjectsPanel();
    void drawModelMenu();
    // Lets the user choose a material folder; returns whether the choice changed. The first entry
    // stands for no texture maps and is left out when it has no name.
    bool chooseMaterial(const char* label, std::string& folder, const char* noneName);
    void drawMaterial(engine::Entity& entity);
    void drawPropertiesPanel();
    void drawEnvironmentPanel();
    void drawLandscapePanel();
    void drawDialogs();
    void drawGizmo(const ImVec2& position, const ImVec2& size);
    void drawSelectionOutline(const ImVec2& position, const ImVec2& size);

    // Shapes the ground under the mouse while the button is held.
    void useBrush(const ImVec2& position, const ImVec2& size, bool hovered, float frameTime);

    // Where the mouse points to in the 3D view.
    glm::vec3 mouseDirection(const ImVec2& position, const ImVec2& size) const;

    void handleShortcuts();
    void stopGame();

    // Editing.
    void addEntity(engine::Shape shape);
    void addModel(const std::filesystem::path& path);
    void placeInView(engine::Entity entity);
    void importDroppedFiles();
    void useMaterial(const std::filesystem::path& folder);
    void findMaterials();
    void duplicateSelected();
    void deleteSelected();
    void focusSelected();
    void restore(const engine::Scene& scene);
    void select(std::uint32_t id) { selected_ = id; }

    // Files.
    bool modified() const { return !(scene_ == savedScene_); }
    void replaceScene(engine::Scene scene, std::filesystem::path path);
    // Runs the action now, or after asking what to do with unsaved changes.
    void whenSaved(std::function<void()> action);
    void requestOpen();
    void requestSaveAs();
    bool save();
    bool saveTo(const std::filesystem::path& path);
    void showError(const std::exception& error);
    void updateTitle();

    engine::Window& window_;
    engine::Renderer& renderer_;
    bool globalIllumination_ = true;
    engine::ModelLibrary models_;
    engine::SceneRenderer sceneRenderer_;

    engine::Scene scene_;
    engine::Scene savedScene_;
    engine::History<engine::Scene> history_;
    std::filesystem::path path_; // Empty until the scene has been saved.
    std::uint32_t selected_ = 0;
    std::unique_ptr<engine::SceneRuntime> game_; // Set while playing.

    engine::Camera camera_;
    engine::FlyCameraController cameraController_;
    engine::ViewRect view_;
    ImGuizmo::OPERATION gizmoOperation_ = ImGuizmo::TRANSLATE;
    ImGuizmo::MODE gizmoMode_ = ImGuizmo::WORLD;

    // The brush that shapes the ground, when one is chosen.
    std::optional<engine::Brush> brush_;
    float brushRadius_ = 25.0f;
    float brushStrength_ = 0.5f;
    float brushLevel_ = 0.0f; // Height where a Flatten stroke began.
    bool brushing_ = false;
    int islandSeed_ = 7;
    std::vector<engine::Entity> built_; // What stood in the way of plants when they last grew.

    // Angles shown in the properties panel. A rotation has many equivalent angles, so they are
    // kept while the rotation itself has not been changed elsewhere.
    glm::vec3 shownAngles_{0.0f};
    glm::quat shownRotation_{0.0f, 0.0f, 0.0f, 0.0f};

    enum class Dialog { None, Open, SaveAs, Unsaved, Error };
    Dialog requestedDialog_ = Dialog::None;
    std::function<void()> afterSaving_;
    std::vector<std::filesystem::path> sceneFiles_;
    std::vector<std::filesystem::path> modelFiles_;
    struct MaterialChoice {
        std::string name;
        std::string folder;
    };
    std::vector<MaterialChoice> materials_; // Sorted by name.
    std::string saveName_;
    std::string errorText_;
    std::string title_;
    bool resetLayout_ = false;
    bool finished_ = false;
};

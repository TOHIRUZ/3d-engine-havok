#include "core/Log.h"
#include "platform/ErrorDialog.h"
#include "platform/Window.h"
#include "renderer/Renderer.h"
#include "scene/Camera.h"
#include "scene/DemoScene.h"
#include "scene/SceneFile.h"
#include "scene/SceneRenderer.h"
#include "scene/SceneRuntime.h"

#include <imgui.h>

#include <chrono>
#include <cstdio>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

using namespace engine;

namespace {

struct Options {
#ifdef NDEBUG
    bool validation = false;
#else
    bool validation = true;
#endif
    bool vsync = true;
    bool globalIllumination = true;
    int width = 1600;
    int height = 900;
    bool help = false;
    std::optional<std::string> scenePath;
    std::optional<std::string> capturePath;
    double captureTime = 3.0;
};

constexpr const char* kHelp = R"(Usage: sandbox [options]
  --scene FILE.json    Play a scene saved in the editor instead of the demo
  --validation         Turn on the Vulkan validation layers (on by default in Debug builds)
  --no-vsync           Do not limit the frame rate to the display
  --size WxH           Size of the window (default 1600x900)
  --no-gi              Turn off light bouncing between surfaces, which is faster
  --capture FILE.bmp   Simulate, save one frame and exit
  --capture-time SEC   Simulated seconds before the capture (default 3)
  --help               Show this text

Controls
  Hold right mouse     Look around
  W A S D, Q E         Move, down and up
  Shift, mouse wheel   Move faster, change the speed
  Left mouse           Shoot a ball
  Space                Pause or resume physics
  R                    Reset the scene
  Esc                  Quit
)";

Options parseOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        const auto value = [&]() -> std::string {
            if (++i >= argc) {
                throw std::invalid_argument(argument + " needs a value");
            }
            return argv[i];
        };
        if (argument == "--validation") {
            options.validation = true;
        } else if (argument == "--no-vsync") {
            options.vsync = false;
        } else if (argument == "--size") {
            const std::string size = value();
            if (std::sscanf(size.c_str(), "%dx%d", &options.width, &options.height) != 2 || options.width < 1 ||
                options.height < 1) {
                throw std::invalid_argument("The size must look like 1600x900");
            }
        } else if (argument == "--no-gi") {
            options.globalIllumination = false;
        } else if (argument == "--scene") {
            options.scenePath = value();
        } else if (argument == "--capture") {
            options.capturePath = value();
        } else if (argument == "--capture-time") {
            options.captureTime = std::stod(value());
        } else if (argument == "--help") {
            options.help = true;
        } else {
            throw std::invalid_argument("Unknown option " + argument + ", see --help");
        }
    }
    return options;
}

// Simulates a fixed amount of time as fast as possible, so that the saved frame is repeatable.
void runCapture(const Options& options, Window& window, Renderer& renderer, const Scene& scene, ModelLibrary& models) {
    const Camera camera = makeStartCamera();
    SceneRenderer sceneRenderer(renderer, models);
    SceneRuntime game(scene, models);
    constexpr double kFrame = 1.0 / 60.0;
    const int frames = static_cast<int>(options.captureTime / kFrame);
    for (int i = 0; i < frames; ++i) {
        if (i == frames / 2) {
            game.shootBall(camera.position, camera.forward());
        }
        game.update(kFrame);
    }
    // Light needs a while to spread from surface to surface.
    constexpr int kWarmUp = 40;
    for (int i = 0; i < kWarmUp + 100; ++i) {
        if (i == kWarmUp) {
            renderer.captureNextFrame(*options.capturePath);
        }
        window.pollEvents();
        game.draw(sceneRenderer);
        renderer.render(camera, scene.lighting());
        if (i >= kWarmUp && !renderer.capturePending()) {
            return;
        }
    }
    throw std::runtime_error("Could not capture a frame");
}

void drawOverlay(const std::string& text) {
    const float margin = ImGui::GetFontSize() * 0.6f;
    ImGui::SetNextWindowPos({margin, margin});
    ImGui::SetNextWindowBgAlpha(0.55f);
    ImGui::Begin("overlay", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImGui::TextUnformatted(text.c_str());
    ImGui::End();
}

void runInteractive(Window& window, Renderer& renderer, const Scene& scene, ModelLibrary& models) {
    std::cout << kHelp << std::endl;
    using Clock = std::chrono::steady_clock;
    const Lighting lighting = scene.lighting();
    SceneRenderer sceneRenderer(renderer, models);
    auto game = std::make_unique<SceneRuntime>(scene, models);
    Camera camera = makeStartCamera();
    FlyCameraController controller;
    bool paused = false;
    auto previousTime = Clock::now();

    while (!window.shouldClose()) {
        const glm::ivec2 size = window.framebufferSize();
        if (size.x == 0 || size.y == 0) {
            window.waitEvents();
            previousTime = Clock::now(); // The game does not run while minimized.
            continue;
        }
        window.pollEvents();
        const auto now = Clock::now();
        const double frameTime = std::chrono::duration<double>(now - previousTime).count();
        previousTime = now;

        if (window.wasPressed(Key::Escape)) {
            window.requestClose();
        }
        if (window.wasPressed(Key::Space)) {
            paused = !paused;
        }
        if (window.wasPressed(Key::R)) {
            game = std::make_unique<SceneRuntime>(scene, models);
        }
        controller.update(camera, window, static_cast<float>(frameTime), {});
        if (window.wasPressed(MouseButton::Left)) {
            game->shootBall(camera.position, camera.forward());
        }
        if (!paused) {
            game->update(frameTime);
        }

        renderer.beginUi();
        char text[256];
        std::snprintf(text, sizeof(text), "%.0f FPS\nОбъектов: %zu%s", ImGui::GetIO().Framerate, game->objectCount(),
                      paused ? "\nПауза" : "");
        drawOverlay(text);
        game->draw(sceneRenderer);
        renderer.render(camera, lighting);
    }
}

} // namespace

int main(int argc, char** argv) {
    bool interactive = true;
    try {
        const Options options = parseOptions(argc, argv);
        if (options.help) {
            std::cout << kHelp;
            return 0;
        }
        interactive = !options.capturePath;
        Window window(options.width, options.height, "Engine sandbox");
        Renderer renderer(window, {options.validation, options.vsync});
        renderer.setGlobalIllumination(options.globalIllumination);
        const Scene scene = options.scenePath ? loadScene(pathFromUtf8(*options.scenePath)) : makeDemoScene();
        ModelLibrary models;
        if (options.capturePath) {
            runCapture(options, window, renderer, scene, models);
        } else {
            runInteractive(window, renderer, scene, models);
        }
        // Lets automated runs fail on Vulkan misuse.
        return renderer.validationErrorCount() == 0 ? 0 : 1;
    } catch (const std::exception& error) {
        // Automated runs must not wait for someone to close a dialog.
        interactive ? showFatalError(error.what()) : logError(error.what());
        return 1;
    }
}

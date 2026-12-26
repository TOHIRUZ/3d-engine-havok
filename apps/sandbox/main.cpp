#include "SandboxScene.h"
#include "core/FixedTimestep.h"
#include "core/Log.h"
#include "platform/Window.h"
#include "renderer/Renderer.h"
#include "scene/Camera.h"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

using namespace engine;

namespace {

constexpr double kPhysicsStep = 1.0 / 60.0;

struct Options {
#ifdef NDEBUG
    bool validation = false;
#else
    bool validation = true;
#endif
    bool vsync = true;
    bool help = false;
    std::optional<std::string> capturePath;
    double captureTime = 3.0;
};

constexpr const char* kHelp = R"(Usage: sandbox [options]
  --validation         Turn on the Vulkan validation layers (on by default in Debug builds)
  --no-vsync           Do not limit the frame rate to the display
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

Camera startCamera() {
    Camera camera;
    camera.position = {3.0f, 6.0f, 20.0f};
    camera.yaw = glm::radians(6.0f);
    camera.pitch = glm::radians(-11.0f);
    return camera;
}

// Simulates a fixed amount of time as fast as possible, so that the saved frame is repeatable.
void runCapture(const Options& options, Window& window, Renderer& renderer, SandboxScene& scene) {
    const Camera camera = startCamera();
    const int steps = static_cast<int>(options.captureTime / kPhysicsStep);
    for (int i = 0; i < steps; ++i) {
        if (i == steps / 2) {
            scene.shootBall(camera.position, camera.forward());
        }
        scene.step(static_cast<float>(kPhysicsStep));
    }
    // A few frames, so that every frame in flight is exercised.
    for (int i = 0; i < 4; ++i) {
        window.pollEvents();
        scene.draw(1.0f);
        renderer.render(camera, {});
    }
    renderer.captureNextFrame(*options.capturePath);
    for (int attempt = 0; renderer.capturePending(); ++attempt) {
        if (attempt == 100) {
            throw std::runtime_error("Could not capture a frame");
        }
        window.pollEvents();
        scene.draw(1.0f);
        renderer.render(camera, {});
    }
}

void runInteractive(Window& window, Renderer& renderer, SandboxScene& scene) {
    std::cout << kHelp << std::endl;
    using Clock = std::chrono::steady_clock;
    Camera camera = startCamera();
    FlyCameraController controller;
    FixedTimestep timestep(kPhysicsStep);
    bool paused = false;
    auto previousTime = Clock::now();
    auto titleTime = previousTime;
    int titleFrames = 0;

    while (!window.shouldClose()) {
        const glm::ivec2 size = window.framebufferSize();
        if (size.x == 0 || size.y == 0) {
            window.waitEvents();
            previousTime = Clock::now(); // Physics does not run while minimized.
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
            scene.reset();
        }
        controller.update(camera, window, static_cast<float>(frameTime));
        if (window.wasPressed(MouseButton::Left)) {
            scene.shootBall(camera.position, camera.forward());
        }

        if (!paused) {
            const int steps = timestep.advance(frameTime);
            for (int i = 0; i < steps; ++i) {
                scene.step(timestep.step());
            }
        }
        scene.draw(timestep.alpha());
        renderer.render(camera, {});

        ++titleFrames;
        const double titleAge = std::chrono::duration<double>(now - titleTime).count();
        if (titleAge >= 0.5) {
            char title[256];
            std::snprintf(title, sizeof(title), "Engine sandbox | %.0f FPS | %zu objects | %s%s", titleFrames / titleAge,
                          scene.objectCount(), renderer.deviceName().c_str(), paused ? " | paused" : "");
            window.setTitle(title);
            titleTime = now;
            titleFrames = 0;
        }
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
        Window window(1600, 900, "Engine sandbox");
        Renderer renderer(window, {options.validation, options.vsync});
        SandboxScene scene(renderer);
        if (options.capturePath) {
            runCapture(options, window, renderer, scene);
        } else {
            runInteractive(window, renderer, scene);
        }
        // Lets automated runs fail on Vulkan misuse.
        return renderer.validationErrorCount() == 0 ? 0 : 1;
    } catch (const std::exception& error) {
        logError(error.what());
#ifdef _WIN32
        // The console closes with the program when it was started from Explorer.
        if (interactive) {
            MessageBoxA(nullptr, error.what(), "Engine sandbox", MB_OK | MB_ICONERROR);
        }
#endif
        return 1;
    }
}

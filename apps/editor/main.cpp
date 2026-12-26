#include "Editor.h"

#include "core/Log.h"
#include "platform/ErrorDialog.h"
#include "scene/SceneFile.h"

#include <chrono>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

using namespace engine;

namespace {

constexpr const char* kHelp = R"(Usage: editor [options]
  --scene FILE.json    Open a scene at the start
  --validation         Turn on the Vulkan validation layers (on by default in Debug builds)
  --no-vsync           Do not limit the frame rate to the display
  --play               Start the game right away
  --capture FILE.bmp   Save the window after 60 frames and exit
  --help               Show this text
)";

struct Options {
#ifdef NDEBUG
    bool validation = false;
#else
    bool validation = true;
#endif
    bool vsync = true;
    bool play = false;
    bool help = false;
    std::optional<std::string> scenePath;
    std::optional<std::string> capturePath;
};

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
        if (argument == "--scene") {
            options.scenePath = value();
        } else if (argument == "--validation") {
            options.validation = true;
        } else if (argument == "--no-vsync") {
            options.vsync = false;
        } else if (argument == "--play") {
            options.play = true;
        } else if (argument == "--capture") {
            options.capturePath = value();
        } else if (argument == "--help") {
            options.help = true;
        } else {
            throw std::invalid_argument("Unknown option " + argument + ", see --help");
        }
    }
    return options;
}

void run(const Options& options, Window& window, Renderer& renderer) {
    Editor editor(window, renderer);
    if (options.scenePath) {
        editor.open(pathFromUtf8(*options.scenePath));
    }
    if (options.play) {
        editor.startGame();
    }

    using Clock = std::chrono::steady_clock;
    auto previousTime = Clock::now();
    for (int frame = 0; !editor.finished(); ++frame) {
        const glm::ivec2 size = window.framebufferSize();
        if ((size.x == 0 || size.y == 0) && !window.shouldClose()) {
            window.waitEvents();
            previousTime = Clock::now(); // The game does not run while minimized.
            continue;
        }
        window.pollEvents();
        const auto now = Clock::now();
        // Captures advance by a fixed amount, so that they do not depend on the machine's speed.
        const double frameTime =
            options.capturePath ? 1.0 / 60.0 : std::chrono::duration<double>(now - previousTime).count();
        previousTime = now;

        if (options.capturePath && frame == 60) {
            renderer.captureNextFrame(*options.capturePath);
        }
        editor.frame(frameTime);
        if (options.capturePath && frame >= 60 && !renderer.capturePending()) {
            return;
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
        Window window(1600, 900, "Редактор", interactive);
        Renderer renderer(window, {options.validation, options.vsync});
        run(options, window, renderer);
        // Lets automated runs fail on Vulkan misuse.
        return renderer.validationErrorCount() == 0 ? 0 : 1;
    } catch (const std::exception& error) {
        // Automated runs must not wait for someone to close a dialog.
        interactive ? showFatalError(error.what()) : logError(error.what());
        return 1;
    }
}

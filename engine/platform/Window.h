#pragma once

#include <glm/glm.hpp>

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

struct GLFWwindow;

namespace engine {

enum class Key { W, A, S, D, Q, E, R, F, Space, Shift, Escape, Count };
enum class MouseButton { Left, Right, Count };

// The application window together with its keyboard and mouse state.
class Window {
public:
    // The size is reduced when it does not fit on the screen.
    Window(int width, int height, const std::string& title, bool maximized = false);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    void pollEvents();
    // Blocks until something happens; used while the window is minimized.
    void waitEvents();
    bool shouldClose() const;
    void requestClose();
    void cancelClose();
    void setTitle(const std::string& title);

    bool isDown(Key key) const;
    bool wasPressed(Key key) const; // True only in the frame the key went down.
    bool isDown(MouseButton button) const;
    bool wasPressed(MouseButton button) const;
    glm::vec2 mouseDelta() const { return mouseDelta_; }
    float scrollDelta() const { return scrollDelta_; }
    // Files dropped onto the window since the last call.
    std::vector<std::filesystem::path> takeDroppedFiles() { return std::exchange(droppedFiles_, {}); }

    // Hides the cursor and lets it move without limits, for mouse look.
    void captureCursor(bool capture);

    // Size in pixels; zero while minimized.
    glm::ivec2 framebufferSize() const;
    GLFWwindow* handle() const { return window_; }
    static std::vector<const char*> requiredVulkanExtensions();

private:
    void updateInput();

    GLFWwindow* window_ = nullptr;
    bool keys_[static_cast<int>(Key::Count)]{};
    bool previousKeys_[static_cast<int>(Key::Count)]{};
    bool buttons_[static_cast<int>(MouseButton::Count)]{};
    bool previousButtons_[static_cast<int>(MouseButton::Count)]{};
    glm::dvec2 cursor_{0.0};
    glm::vec2 mouseDelta_{0.0f};
    float scrollDelta_ = 0.0f;
    float pendingScroll_ = 0.0f;
    std::vector<std::filesystem::path> droppedFiles_;
    bool cursorCaptured_ = false;
    bool ignoreNextMouseDelta_ = true;
};

} // namespace engine

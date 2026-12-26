#include "platform/Window.h"

#include "core/Path.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <iterator>
#include <stdexcept>

namespace engine {
namespace {

// Same order as Key and MouseButton.
constexpr int kKeyCodes[] = {GLFW_KEY_W, GLFW_KEY_A, GLFW_KEY_S,     GLFW_KEY_D,          GLFW_KEY_Q,
                             GLFW_KEY_E, GLFW_KEY_R, GLFW_KEY_F, GLFW_KEY_SPACE, GLFW_KEY_LEFT_SHIFT, GLFW_KEY_ESCAPE};
static_assert(std::size(kKeyCodes) == static_cast<std::size_t>(Key::Count));
constexpr int kButtonCodes[] = {GLFW_MOUSE_BUTTON_LEFT, GLFW_MOUSE_BUTTON_RIGHT};
static_assert(std::size(kButtonCodes) == static_cast<std::size_t>(MouseButton::Count));

std::runtime_error glfwFailure(const char* what) {
    const char* description = nullptr;
    glfwGetError(&description);
    return std::runtime_error(std::string(what) + (description ? std::string(": ") + description : ""));
}

} // namespace

Window::Window(int width, int height, const std::string& title, bool maximized) {
    if (!glfwInit()) {
        throw glfwFailure("Could not initialize the window system");
    }
    if (!glfwVulkanSupported()) {
        glfwTerminate();
        throw std::runtime_error("Vulkan is not available. Update the graphics driver.");
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_MAXIMIZED, maximized ? GLFW_TRUE : GLFW_FALSE);
    if (GLFWmonitor* monitor = glfwGetPrimaryMonitor()) {
        // Keeps the title bar and borders on screen, too.
        int x = 0, y = 0, availableWidth = 0, availableHeight = 0;
        glfwGetMonitorWorkarea(monitor, &x, &y, &availableWidth, &availableHeight);
        if (availableWidth > 0 && availableHeight > 0) {
            width = std::min(width, availableWidth * 9 / 10);
            height = std::min(height, availableHeight * 85 / 100);
            glfwWindowHint(GLFW_POSITION_X, x + (availableWidth - width) / 2);
            glfwWindowHint(GLFW_POSITION_Y, y + (availableHeight - height) / 2);
        }
    }
    window_ = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!window_) {
        const auto failure = glfwFailure("Could not create the window");
        glfwTerminate();
        throw failure;
    }
    glfwSetWindowUserPointer(window_, this);
    glfwSetScrollCallback(window_, [](GLFWwindow* window, double, double y) {
        static_cast<Window*>(glfwGetWindowUserPointer(window))->pendingScroll_ += static_cast<float>(y);
    });
    glfwSetDropCallback(window_, [](GLFWwindow* window, int count, const char** paths) {
        auto& files = static_cast<Window*>(glfwGetWindowUserPointer(window))->droppedFiles_;
        for (int i = 0; i < count; ++i) {
            files.push_back(pathFromUtf8(paths[i]));
        }
    });
    // Keeps clicks shorter than a frame from being missed by updateInput().
    glfwSetInputMode(window_, GLFW_STICKY_KEYS, GLFW_TRUE);
    glfwSetInputMode(window_, GLFW_STICKY_MOUSE_BUTTONS, GLFW_TRUE);
}

Window::~Window() {
    glfwDestroyWindow(window_);
    glfwTerminate();
}

void Window::pollEvents() {
    glfwPollEvents();
    updateInput();
}

void Window::waitEvents() {
    glfwWaitEvents();
    updateInput();
}

void Window::updateInput() {
    std::copy(std::begin(keys_), std::end(keys_), std::begin(previousKeys_));
    std::copy(std::begin(buttons_), std::end(buttons_), std::begin(previousButtons_));
    for (std::size_t i = 0; i < std::size(kKeyCodes); ++i) {
        keys_[i] = glfwGetKey(window_, kKeyCodes[i]) == GLFW_PRESS;
    }
    for (std::size_t i = 0; i < std::size(kButtonCodes); ++i) {
        buttons_[i] = glfwGetMouseButton(window_, kButtonCodes[i]) == GLFW_PRESS;
    }

    glm::dvec2 cursor;
    glfwGetCursorPos(window_, &cursor.x, &cursor.y);
    mouseDelta_ = ignoreNextMouseDelta_ ? glm::vec2(0.0f) : glm::vec2(cursor - cursor_);
    cursor_ = cursor;
    ignoreNextMouseDelta_ = false;

    scrollDelta_ = pendingScroll_;
    pendingScroll_ = 0.0f;
}

bool Window::shouldClose() const { return glfwWindowShouldClose(window_); }
void Window::requestClose() { glfwSetWindowShouldClose(window_, GLFW_TRUE); }
void Window::cancelClose() { glfwSetWindowShouldClose(window_, GLFW_FALSE); }
void Window::setTitle(const std::string& title) { glfwSetWindowTitle(window_, title.c_str()); }

bool Window::isDown(Key key) const { return keys_[static_cast<int>(key)]; }
bool Window::wasPressed(Key key) const { return isDown(key) && !previousKeys_[static_cast<int>(key)]; }
bool Window::isDown(MouseButton button) const { return buttons_[static_cast<int>(button)]; }
bool Window::wasPressed(MouseButton button) const {
    return isDown(button) && !previousButtons_[static_cast<int>(button)];
}

void Window::captureCursor(bool capture) {
    if (capture == cursorCaptured_) {
        return;
    }
    cursorCaptured_ = capture;
    glfwSetInputMode(window_, GLFW_CURSOR, capture ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    if (glfwRawMouseMotionSupported()) {
        glfwSetInputMode(window_, GLFW_RAW_MOUSE_MOTION, capture ? GLFW_TRUE : GLFW_FALSE);
    }
    // The cursor jumps when its mode changes, and what it did before that was not looking around.
    ignoreNextMouseDelta_ = true;
    mouseDelta_ = glm::vec2(0.0f);
}

glm::ivec2 Window::framebufferSize() const {
    glm::ivec2 size;
    glfwGetFramebufferSize(window_, &size.x, &size.y);
    return size;
}

std::vector<const char*> Window::requiredVulkanExtensions() {
    std::uint32_t count = 0;
    const char** names = glfwGetRequiredInstanceExtensions(&count);
    return {names, names + count};
}

} // namespace engine

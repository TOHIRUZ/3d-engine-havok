#pragma once

#include <volk.h>

#include <cstdint>

namespace engine {

class VulkanDevice;
class Window;

// Runs Dear ImGui on the engine's window and Vulkan device. Owned by Renderer.
class UiLayer {
public:
    UiLayer(const Window& window, const VulkanDevice& device, VkFormat outputFormat, std::uint32_t swapchainImages);
    ~UiLayer();
    UiLayer(const UiLayer&) = delete;
    UiLayer& operator=(const UiLayer&) = delete;

    void beginFrame();
    // Finishes the frame if beginFrame() started one; without one, nothing will be drawn.
    void endFrame();
    // Draws the finished frame inside an active rendering pass.
    void record(VkCommandBuffer commands);

    void setOutputFormat(VkFormat format);

private:
    VkFormat outputFormat_;
    bool frameStarted_ = false;
    bool frameReady_ = false;
};

} // namespace engine

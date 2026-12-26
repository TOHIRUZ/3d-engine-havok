#pragma once

#include "renderer/VulkanDevice.h"
#include "scene/Material.h"

#include <array>

namespace engine {

// A cube map of the sky for ambient light and reflections. Mip levels 0 to 4 are blurred for
// roughness 0 to 1, and the last level holds diffuse light. Updated only when the light changes.
class SkyEnvironment {
public:
    explicit SkyEnvironment(const VulkanDevice& device);
    ~SkyEnvironment();
    SkyEnvironment(const SkyEnvironment&) = delete;
    SkyEnvironment& operator=(const SkyEnvironment&) = delete;

    void update(VkCommandBuffer commands, const Lighting& lighting);

    // Always in the layout VK_IMAGE_LAYOUT_GENERAL.
    VkImageView view() const { return cube_.view; }
    VkSampler sampler() const { return sampler_; }

private:
    static constexpr std::uint32_t kLevels = 6;

    const VulkanDevice& device_;
    Image cube_;
    VkImageView sharpView_ = VK_NULL_HANDLE; // Only mip level 0.
    std::array<VkImageView, kLevels> outputViews_{};
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, kLevels> sets_{};
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline renderPipeline_ = VK_NULL_HANDLE;
    VkPipeline filterPipeline_ = VK_NULL_HANDLE;
    Lighting current_;
    bool valid_ = false;
};

} // namespace engine

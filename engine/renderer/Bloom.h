#pragma once

#include "renderer/DescriptorSets.h"

#include <memory>
#include <vector>

namespace engine {

// The glow around bright things: the image is shrunk step by step and the steps are added up on
// the way back. The result has half the size of the scene.
class Bloom {
public:
    explicit Bloom(const VulkanDevice& device);
    ~Bloom();
    Bloom(const Bloom&) = delete;
    Bloom& operator=(const Bloom&) = delete;

    // Call again when the scene image changes. The graphics card must be idle.
    void setSource(const Image& scene);
    // Reads the given part of the scene and writes the matching part of the result.
    void update(VkCommandBuffer commands, const VkRect2D& view);

    // Always in the layout VK_IMAGE_LAYOUT_GENERAL.
    VkDescriptorImageInfo result() const { return {sampler_, levelViews_.front(), VK_IMAGE_LAYOUT_GENERAL}; }

private:
    void release();

    const VulkanDevice& device_;
    VkSampler sampler_ = VK_NULL_HANDLE;
    std::unique_ptr<DescriptorSets> sets_; // Down for every level, then up for all but the last.
    Image image_;
    std::vector<VkImageView> levelViews_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline downPipeline_ = VK_NULL_HANDLE;
    VkPipeline upPipeline_ = VK_NULL_HANDLE;
    bool initialized_ = false;
};

} // namespace engine

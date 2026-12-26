#pragma once

#include "renderer/DescriptorSets.h"

#include <array>

namespace engine {

// Haze that is lit by the sun and shadowed by the scene, which makes light shafts visible. The
// view is divided into cells, see shaders/fog.glsl.
class VolumetricFog {
public:
    // The layout of the frame's descriptors, which the shaders read the light from.
    VolumetricFog(const VulkanDevice& device, VkDescriptorSetLayout frameLayout);
    ~VolumetricFog();
    VolumetricFog(const VolumetricFog&) = delete;
    VolumetricFog& operator=(const VolumetricFog&) = delete;

    void update(VkCommandBuffer commands, VkDescriptorSet frame);

    // Light added on the way to the camera and, in alpha, the fraction of light that remains.
    // Always in the layout VK_IMAGE_LAYOUT_GENERAL.
    VkDescriptorImageInfo result() const { return {sampler_, result_.view, VK_IMAGE_LAYOUT_GENERAL}; }

private:
    const VulkanDevice& device_;
    DescriptorSets sets_;
    VkSampler sampler_ = VK_NULL_HANDLE;
    std::array<Image, 2> scattering_; // This frame's and the previous one's, in turns.
    Image result_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline scatterPipeline_ = VK_NULL_HANDLE;
    VkPipeline sumPipeline_ = VK_NULL_HANDLE;
    std::uint32_t frame_ = 0;
};

} // namespace engine

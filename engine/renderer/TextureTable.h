#pragma once

#include "assets/Model.h"
#include "renderer/VulkanDevice.h"

#include <vector>

namespace engine {

// All material textures in one descriptor array. Shaders pick them by index, so meshes with
// different textures can share a draw call.
class TextureTable {
public:
    static constexpr std::uint32_t kCapacity = 4096;
    static constexpr std::uint32_t kWhite = 0; // Index of a white pixel, for "no texture".

    explicit TextureTable(const VulkanDevice& device);
    ~TextureTable();
    TextureTable(const TextureTable&) = delete;
    TextureTable& operator=(const TextureTable&) = delete;

    // Uploads the texture with all its mip levels and returns its index.
    std::uint32_t add(const TextureData& texture);

    VkDescriptorSetLayout setLayout() const { return setLayout_; }
    VkDescriptorSet descriptors() const { return set_; }

private:
    const VulkanDevice& device_;
    std::vector<Image> images_;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
};

} // namespace engine

#pragma once

#include "renderer/VulkanDevice.h"

#include <span>
#include <vector>

namespace engine {

struct DescriptorBinding {
    VkDescriptorType type;
    std::uint32_t count = 1;
};

// A descriptor set layout, whose bindings are numbered in order, and a fixed number of sets.
class DescriptorSets {
public:
    DescriptorSets(const VulkanDevice& device, std::vector<DescriptorBinding> bindings, std::uint32_t setCount);
    ~DescriptorSets();
    DescriptorSets(const DescriptorSets&) = delete;
    DescriptorSets& operator=(const DescriptorSets&) = delete;

    VkDescriptorSetLayout layout() const { return layout_; }
    VkDescriptorSet operator[](std::size_t index) const { return sets_[index]; }

    // The set must not be in use by the graphics card.
    void write(std::size_t set, std::uint32_t binding, const VkDescriptorImageInfo& image, std::uint32_t element = 0);

private:
    const VulkanDevice& device_;
    std::vector<DescriptorBinding> bindings_;
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    std::vector<VkDescriptorSet> sets_;
};

} // namespace engine

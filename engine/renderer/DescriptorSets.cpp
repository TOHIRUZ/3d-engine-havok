#include "renderer/DescriptorSets.h"

#include <utility>

namespace engine {

DescriptorSets::DescriptorSets(const VulkanDevice& device, std::vector<DescriptorBinding> bindings,
                               std::uint32_t setCount)
    : device_(device), bindings_(std::move(bindings)), sets_(setCount) {
    std::vector<VkDescriptorSetLayoutBinding> layoutBindings;
    std::vector<VkDescriptorPoolSize> poolSizes;
    for (const DescriptorBinding& binding : bindings_) {
        layoutBindings.push_back({static_cast<std::uint32_t>(layoutBindings.size()), binding.type, binding.count,
                                  VK_SHADER_STAGE_ALL, nullptr});
        poolSizes.push_back({binding.type, binding.count * setCount});
    }
    VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layoutInfo.bindingCount = static_cast<std::uint32_t>(layoutBindings.size());
    layoutInfo.pBindings = layoutBindings.data();
    checkVk(vkCreateDescriptorSetLayout(device.handle(), &layoutInfo, nullptr, &layout_),
            "Creating a descriptor set layout");

    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = setCount;
    poolInfo.poolSizeCount = static_cast<std::uint32_t>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    checkVk(vkCreateDescriptorPool(device.handle(), &poolInfo, nullptr, &pool_), "Creating a descriptor pool");

    const std::vector<VkDescriptorSetLayout> layouts(setCount, layout_);
    VkDescriptorSetAllocateInfo allocateInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocateInfo.descriptorPool = pool_;
    allocateInfo.descriptorSetCount = setCount;
    allocateInfo.pSetLayouts = layouts.data();
    checkVk(vkAllocateDescriptorSets(device.handle(), &allocateInfo, sets_.data()), "Allocating descriptor sets");
}

DescriptorSets::~DescriptorSets() {
    vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vkDestroyDescriptorSetLayout(device_.handle(), layout_, nullptr);
}

void DescriptorSets::write(std::size_t set, std::uint32_t binding, const VkDescriptorImageInfo& image,
                           std::uint32_t element) {
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = sets_[set];
    write.dstBinding = binding;
    write.dstArrayElement = element;
    write.descriptorCount = 1;
    write.descriptorType = bindings_[binding].type;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(device_.handle(), 1, &write, 0, nullptr);
}

} // namespace engine

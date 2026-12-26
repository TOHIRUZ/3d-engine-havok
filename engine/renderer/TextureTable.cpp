#include "renderer/TextureTable.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <stdexcept>

namespace engine {

TextureTable::TextureTable(const VulkanDevice& device) : device_(device) {
    VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samplerInfo.maxLod = VK_LOD_CLAMP_NONE;
    samplerInfo.anisotropyEnable = device.maxAnisotropy() > 1.0f;
    samplerInfo.maxAnisotropy = std::clamp(device.maxAnisotropy(), 1.0f, 8.0f);
    checkVk(vkCreateSampler(device.handle(), &samplerInfo, nullptr, &sampler_), "Creating a sampler");

    const std::array bindings{
        VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, &sampler_},
        VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kCapacity, VK_SHADER_STAGE_FRAGMENT_BIT,
                                     nullptr}};
    // Textures can be added while earlier frames that do not use them are still being drawn.
    const std::array<VkDescriptorBindingFlags, 2> bindingFlags{
        0, VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT};
    VkDescriptorSetLayoutBindingFlagsCreateInfo flagsInfo{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    flagsInfo.bindingCount = static_cast<std::uint32_t>(bindingFlags.size());
    flagsInfo.pBindingFlags = bindingFlags.data();
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.pNext = &flagsInfo;
    setInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    setInfo.bindingCount = static_cast<std::uint32_t>(bindings.size());
    setInfo.pBindings = bindings.data();
    checkVk(vkCreateDescriptorSetLayout(device.handle(), &setInfo, nullptr, &setLayout_),
            "Creating a descriptor set layout");

    const std::array poolSizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLER, 1},
                               VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kCapacity}};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = static_cast<std::uint32_t>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    checkVk(vkCreateDescriptorPool(device.handle(), &poolInfo, nullptr, &pool_), "Creating a descriptor pool");
    VkDescriptorSetAllocateInfo allocateInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocateInfo.descriptorPool = pool_;
    allocateInfo.descriptorSetCount = 1;
    allocateInfo.pSetLayouts = &setLayout_;
    checkVk(vkAllocateDescriptorSets(device.handle(), &allocateInfo, &set_), "Allocating a descriptor set");

    add({1, 1, false, {255, 255, 255, 255}});
}

TextureTable::~TextureTable() {
    for (Image& image : images_) {
        device_.destroyImage(image);
    }
    vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    vkDestroyDescriptorSetLayout(device_.handle(), setLayout_, nullptr);
    vkDestroySampler(device_.handle(), sampler_, nullptr);
}

std::uint32_t TextureTable::add(const TextureData& texture) {
    if (images_.size() >= kCapacity) {
        throw std::runtime_error("Too many textures");
    }
    const std::size_t bytes = static_cast<std::size_t>(texture.width) * texture.height * 4;
    if (bytes == 0 || texture.pixels.size() != bytes) {
        throw std::invalid_argument("Texture data does not match its size");
    }
    ImageDesc desc;
    desc.extent = {texture.width, texture.height};
    desc.format = texture.srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    desc.mipLevels = static_cast<std::uint32_t>(std::bit_width(std::max(texture.width, texture.height)));
    const Image image = device_.createImage(desc);
    images_.push_back(image);

    Buffer staging = device_.createBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferMemory::Upload);
    std::memcpy(staging.mapped, texture.pixels.data(), bytes);
    device_.submitAndWait([&](VkCommandBuffer commands) {
        const auto barrier = [&](std::uint32_t level, std::uint32_t count, VkImageLayout from, VkImageLayout to) {
            VkImageMemoryBarrier2 info{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            info.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            info.srcAccessMask = from == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_2_TRANSFER_WRITE_BIT;
            info.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            info.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT |
                                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
            info.oldLayout = from;
            info.newLayout = to;
            info.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            info.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            info.image = image.handle;
            info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, count, 0, 1};
            VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dependency.imageMemoryBarrierCount = 1;
            dependency.pImageMemoryBarriers = &info;
            vkCmdPipelineBarrier2(commands, &dependency);
        };
        barrier(0, desc.mipLevels, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {texture.width, texture.height, 1};
        vkCmdCopyBufferToImage(commands, staging.handle, image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);

        // Each level is the previous one at half the size.
        const auto sizeAt = [&](std::uint32_t level) {
            return VkOffset3D{static_cast<std::int32_t>(std::max(texture.width >> level, 1u)),
                              static_cast<std::int32_t>(std::max(texture.height >> level, 1u)), 1};
        };
        for (std::uint32_t level = 1; level < desc.mipLevels; ++level) {
            barrier(level - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1};
            blit.srcOffsets[1] = sizeAt(level - 1);
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
            blit.dstOffsets[1] = sizeAt(level);
            vkCmdBlitImage(commands, image.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image.handle,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            barrier(level - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        barrier(desc.mipLevels - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    device_.destroyBuffer(staging);

    const auto index = static_cast<std::uint32_t>(images_.size() - 1);
    const VkDescriptorImageInfo imageInfo{VK_NULL_HANDLE, image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set_;
    write.dstBinding = 1;
    write.dstArrayElement = index;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(device_.handle(), 1, &write, 0, nullptr);
    return index;
}

} // namespace engine

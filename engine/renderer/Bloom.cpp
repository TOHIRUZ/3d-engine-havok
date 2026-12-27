#include "renderer/Bloom.h"

#include "renderer/PipelineBuilder.h"

#include "shaders/bloom_down_comp.h"
#include "shaders/bloom_up_comp.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>

namespace engine {
namespace {

constexpr std::uint32_t kMaxLevels = 8;

struct Push {
    glm::ivec2 sourceOffset; // In pixels, like all of these.
    glm::ivec2 sourceSize;
    glm::ivec2 targetSize;
    std::uint32_t first; // Reads the scene rather than another level.
};

const std::vector<DescriptorBinding> kBindings{{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER},
                                               {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE}};

} // namespace

Bloom::Bloom(const VulkanDevice& device)
    : device_(device), sets_(std::make_unique<DescriptorSets>(device, kBindings, 2 * kMaxLevels)) {
    VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    checkVk(vkCreateSampler(device.handle(), &samplerInfo, nullptr, &sampler_), "Creating a sampler");

    const VkPushConstantRange pushRange{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)};
    const VkDescriptorSetLayout setLayout = sets_->layout();
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &setLayout;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    checkVk(vkCreatePipelineLayout(device.handle(), &layoutInfo, nullptr, &layout_), "Creating a pipeline layout");
    downPipeline_ = createComputePipeline(device.handle(), layout_, bloom_down_comp);
    upPipeline_ = createComputePipeline(device.handle(), layout_, bloom_up_comp);
}

Bloom::~Bloom() {
    release();
    vkDestroyPipeline(device_.handle(), downPipeline_, nullptr);
    vkDestroyPipeline(device_.handle(), upPipeline_, nullptr);
    vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
    vkDestroySampler(device_.handle(), sampler_, nullptr);
}

void Bloom::release() {
    for (const VkImageView view : levelViews_) {
        vkDestroyImageView(device_.handle(), view, nullptr);
    }
    levelViews_.clear();
    device_.destroyImage(image_);
}

void Bloom::setSource(const Image& scene) {
    release();
    ImageDesc desc;
    desc.extent = {std::max((scene.extent.width + 1) / 2, 1u), std::max((scene.extent.height + 1) / 2, 1u)};
    desc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    desc.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    desc.mipLevels = 1;
    while (desc.mipLevels < kMaxLevels && (std::min(desc.extent.width, desc.extent.height) >> desc.mipLevels) >= 4) {
        ++desc.mipLevels;
    }
    image_ = device_.createImage(desc);
    initialized_ = false;
    for (std::uint32_t level = 0; level < desc.mipLevels; ++level) {
        levelViews_.push_back(
            device_.createView(image_, VK_IMAGE_VIEW_TYPE_2D, {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1}));
    }
    for (std::uint32_t level = 0; level < desc.mipLevels; ++level) {
        const VkDescriptorImageInfo target{VK_NULL_HANDLE, levelViews_[level], VK_IMAGE_LAYOUT_GENERAL};
        sets_->write(level, 0,
                     level == 0 ? VkDescriptorImageInfo{sampler_, scene.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
                                : VkDescriptorImageInfo{sampler_, levelViews_[level - 1], VK_IMAGE_LAYOUT_GENERAL});
        sets_->write(level, 1, target);
        if (level + 1 < desc.mipLevels) {
            sets_->write(kMaxLevels + level, 0, {sampler_, levelViews_[level + 1], VK_IMAGE_LAYOUT_GENERAL});
            sets_->write(kMaxLevels + level, 1, target);
        }
    }
}

void Bloom::update(VkCommandBuffer commands, const VkRect2D& view) {
    constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    constexpr VkAccessFlags2 kRead = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    constexpr VkAccessFlags2 kWrite = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    const auto barrier = [&](VkImageLayout from, VkPipelineStageFlags2 srcStage, VkAccessFlags2 written,
                             VkPipelineStageFlags2 dstStage, VkAccessFlags2 used) {
        VkImageMemoryBarrier2 memory{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        memory.srcStageMask = srcStage;
        memory.srcAccessMask = written;
        memory.dstStageMask = dstStage;
        memory.dstAccessMask = used;
        memory.oldLayout = from;
        memory.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        memory.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        memory.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        memory.image = image_.handle;
        memory.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.imageMemoryBarrierCount = 1;
        info.pImageMemoryBarriers = &memory;
        vkCmdPipelineBarrier2(commands, &info);
    };
    barrier(initialized_ ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            0, kCompute, kRead | kWrite);
    initialized_ = true;

    const auto levels = static_cast<std::uint32_t>(levelViews_.size());
    std::array<glm::ivec2, kMaxLevels> sizes{};
    glm::ivec2 size(view.extent.width, view.extent.height);
    for (std::uint32_t level = 0; level < levels; ++level) {
        // Never beyond the image, whose sizes round down.
        const glm::ivec2 full(std::max(image_.extent.width >> level, 1u), std::max(image_.extent.height >> level, 1u));
        sizes[level] = size = glm::clamp((size + 1) / 2, glm::ivec2(1), full);
    }
    smallest_ = {static_cast<std::uint32_t>(sizes[levels - 1].x), static_cast<std::uint32_t>(sizes[levels - 1].y)};
    const auto dispatch = [&](std::uint32_t set, const Push& push) {
        const VkDescriptorSet descriptors = (*sets_)[set];
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 1, &descriptors, 0, nullptr);
        vkCmdPushConstants(commands, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
        vkCmdDispatch(commands, static_cast<std::uint32_t>(push.targetSize.x + 7) / 8,
                      static_cast<std::uint32_t>(push.targetSize.y + 7) / 8, 1);
        barrier(VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite, kCompute, kRead | kWrite);
    };
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, downPipeline_);
    for (std::uint32_t level = 0; level < levels; ++level) {
        if (level == 0) {
            dispatch(0, {{view.offset.x, view.offset.y}, {view.extent.width, view.extent.height}, sizes[0], 1});
        } else {
            dispatch(level, {{0, 0}, sizes[level - 1], sizes[level], 0});
        }
    }
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, upPipeline_);
    for (std::uint32_t level = levels - 1; level-- > 0;) {
        dispatch(kMaxLevels + level, {{0, 0}, sizes[level + 1], sizes[level], 0});
    }
    barrier(VK_IMAGE_LAYOUT_GENERAL, kCompute, kWrite,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COPY_BIT,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT);
}

VkExtent2D Bloom::copySmallest(VkCommandBuffer commands, const Buffer& target) const {
    const VkExtent2D size{std::min(smallest_.width, 64u), std::min(smallest_.height, 64u)};
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, static_cast<std::uint32_t>(levelViews_.size()) - 1, 0, 1};
    copy.imageExtent = {size.width, size.height, 1};
    vkCmdCopyImageToBuffer(commands, image_.handle, VK_IMAGE_LAYOUT_GENERAL, target.handle, 1, &copy);
    VkBufferMemoryBarrier2 toHost{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
    toHost.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    toHost.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    toHost.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    toHost.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    toHost.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toHost.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    toHost.buffer = target.handle;
    toHost.size = VK_WHOLE_SIZE;
    VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    info.bufferMemoryBarrierCount = 1;
    info.pBufferMemoryBarriers = &toHost;
    vkCmdPipelineBarrier2(commands, &info);
    return size;
}

} // namespace engine

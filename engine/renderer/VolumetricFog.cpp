#include "renderer/VolumetricFog.h"

#include "renderer/PipelineBuilder.h"

#include "shaders/fog_scatter_comp.h"
#include "shaders/fog_sum_comp.h"

namespace engine {
namespace {

// Must match shaders/fog.glsl.
constexpr VkExtent3D kCells{160, 90, 64};

} // namespace

VolumetricFog::VolumetricFog(const VulkanDevice& device, VkDescriptorSetLayout frameLayout)
    : device_(device),
      sets_(device,
            {{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE},
             {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER},
             {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE}},
            2) {
    VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    checkVk(vkCreateSampler(device.handle(), &samplerInfo, nullptr, &sampler_), "Creating a sampler");

    ImageDesc desc;
    desc.extent = {kCells.width, kCells.height};
    desc.depth = kCells.depth;
    desc.viewType = VK_IMAGE_VIEW_TYPE_3D;
    desc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    desc.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    result_ = device.createImage(desc);
    for (Image& image : scattering_) {
        image = device.createImage(desc);
    }
    for (std::uint32_t i = 0; i < 2; ++i) {
        sets_.write(i, 0, {VK_NULL_HANDLE, scattering_[i].view, VK_IMAGE_LAYOUT_GENERAL});
        sets_.write(i, 1, {sampler_, scattering_[1 - i].view, VK_IMAGE_LAYOUT_GENERAL});
        sets_.write(i, 2, {VK_NULL_HANDLE, result_.view, VK_IMAGE_LAYOUT_GENERAL});
    }

    const std::array layouts{frameLayout, sets_.layout()};
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = static_cast<std::uint32_t>(layouts.size());
    layoutInfo.pSetLayouts = layouts.data();
    checkVk(vkCreatePipelineLayout(device.handle(), &layoutInfo, nullptr, &layout_), "Creating a pipeline layout");
    scatterPipeline_ = createComputePipeline(device.handle(), layout_, fog_scatter_comp);
    sumPipeline_ = createComputePipeline(device.handle(), layout_, fog_sum_comp);
}

VolumetricFog::~VolumetricFog() {
    vkDestroyPipeline(device_.handle(), scatterPipeline_, nullptr);
    vkDestroyPipeline(device_.handle(), sumPipeline_, nullptr);
    vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
    vkDestroySampler(device_.handle(), sampler_, nullptr);
    device_.destroyImage(result_);
    for (Image& image : scattering_) {
        device_.destroyImage(image);
    }
}

void VolumetricFog::update(VkCommandBuffer commands, VkDescriptorSet frame) {
    constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    constexpr VkAccessFlags2 kRead = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    constexpr VkAccessFlags2 kWrite = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    const auto barrier = [commands](const Image& image, bool first, VkPipelineStageFlags2 from, VkAccessFlags2 written,
                                    VkPipelineStageFlags2 to, VkAccessFlags2 used) {
        VkImageMemoryBarrier2 memory{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        memory.srcStageMask = from;
        memory.srcAccessMask = written;
        memory.dstStageMask = to;
        memory.dstAccessMask = used;
        memory.oldLayout = first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_GENERAL;
        memory.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        memory.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        memory.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        memory.image = image.handle;
        memory.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.imageMemoryBarrierCount = 1;
        info.pImageMemoryBarriers = &memory;
        vkCmdPipelineBarrier2(commands, &info);
    };
    const std::uint32_t current = frame_ % 2;
    const bool first = frame_++ == 0;
    barrier(scattering_[current], first, kCompute, kWrite, kCompute, kWrite);
    barrier(scattering_[1 - current], first, kCompute, kWrite, kCompute, kRead);
    barrier(result_, first, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, kCompute, kWrite);

    const std::array sets{frame, sets_[current]};
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0,
                            static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, scatterPipeline_);
    vkCmdDispatch(commands, kCells.width / 8, (kCells.height + 7) / 8, kCells.depth / 4);
    barrier(scattering_[current], false, kCompute, kWrite, kCompute, kRead);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, sumPipeline_);
    vkCmdDispatch(commands, kCells.width / 8, (kCells.height + 7) / 8, 1);
    barrier(result_, false, kCompute, kWrite, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
}

} // namespace engine

#include "renderer/SkyEnvironment.h"

#include "renderer/PipelineBuilder.h"

#include "shaders/sky_cube_comp.h"
#include "shaders/sky_filter_comp.h"

namespace engine {
namespace {

constexpr std::uint32_t kSize = 128;

struct Push {
    glm::vec4 directionToSun;
    glm::vec4 sunIlluminance;
    glm::vec4 directionToMoon;
    glm::vec4 moonIlluminance;
    float roughness;
    std::uint32_t diffuse;
};

} // namespace

SkyEnvironment::SkyEnvironment(const VulkanDevice& device) : device_(device) {
    ImageDesc desc;
    desc.extent = {kSize, kSize};
    desc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    desc.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    desc.mipLevels = kLevels;
    desc.layers = 6;
    desc.viewType = VK_IMAGE_VIEW_TYPE_CUBE;
    cube_ = device.createImage(desc);
    sharpView_ = device.createView(cube_, VK_IMAGE_VIEW_TYPE_CUBE, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6});

    VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samplerInfo.maxLod = VK_LOD_CLAMP_NONE;
    checkVk(vkCreateSampler(device.handle(), &samplerInfo, nullptr, &sampler_), "Creating a sampler");

    const std::array bindings{
        VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT,
                                     nullptr}};
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = static_cast<std::uint32_t>(bindings.size());
    setInfo.pBindings = bindings.data();
    checkVk(vkCreateDescriptorSetLayout(device.handle(), &setInfo, nullptr, &setLayout_),
            "Creating a descriptor set layout");

    const std::array poolSizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kLevels},
                               VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kLevels}};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = kLevels;
    poolInfo.poolSizeCount = static_cast<std::uint32_t>(poolSizes.size());
    poolInfo.pPoolSizes = poolSizes.data();
    checkVk(vkCreateDescriptorPool(device.handle(), &poolInfo, nullptr, &pool_), "Creating a descriptor pool");

    for (std::uint32_t level = 0; level < kLevels; ++level) {
        outputViews_[level] =
            device.createView(cube_, VK_IMAGE_VIEW_TYPE_2D_ARRAY, {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 6});
        VkDescriptorSetAllocateInfo allocateInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocateInfo.descriptorPool = pool_;
        allocateInfo.descriptorSetCount = 1;
        allocateInfo.pSetLayouts = &setLayout_;
        checkVk(vkAllocateDescriptorSets(device.handle(), &allocateInfo, &sets_[level]), "Allocating a descriptor set");

        const VkDescriptorImageInfo output{VK_NULL_HANDLE, outputViews_[level], VK_IMAGE_LAYOUT_GENERAL};
        const VkDescriptorImageInfo input{sampler_, sharpView_, VK_IMAGE_LAYOUT_GENERAL};
        std::array<VkWriteDescriptorSet, 2> writes{};
        for (std::uint32_t binding = 0; binding < writes.size(); ++binding) {
            writes[binding].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[binding].dstSet = sets_[level];
            writes[binding].dstBinding = binding;
            writes[binding].descriptorCount = 1;
            writes[binding].descriptorType = bindings[binding].descriptorType;
            writes[binding].pImageInfo = binding == 0 ? &output : &input;
        }
        vkUpdateDescriptorSets(device.handle(), static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
    }

    const VkPushConstantRange pushRange{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &setLayout_;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &pushRange;
    checkVk(vkCreatePipelineLayout(device.handle(), &layoutInfo, nullptr, &layout_), "Creating a pipeline layout");
    renderPipeline_ = createComputePipeline(device.handle(), layout_, sky_cube_comp);
    filterPipeline_ = createComputePipeline(device.handle(), layout_, sky_filter_comp);
}

SkyEnvironment::~SkyEnvironment() {
    const VkDevice device = device_.handle();
    vkDestroyPipeline(device, renderPipeline_, nullptr);
    vkDestroyPipeline(device, filterPipeline_, nullptr);
    vkDestroyPipelineLayout(device, layout_, nullptr);
    vkDestroyDescriptorPool(device, pool_, nullptr);
    vkDestroyDescriptorSetLayout(device, setLayout_, nullptr);
    vkDestroySampler(device, sampler_, nullptr);
    for (const VkImageView view : outputViews_) {
        vkDestroyImageView(device, view, nullptr);
    }
    vkDestroyImageView(device, sharpView_, nullptr);
    device_.destroyImage(cube_);
}

void SkyEnvironment::update(VkCommandBuffer commands, const Lighting& lighting) {
    const bool unchanged = valid_ && lighting.directionToSun == current_.directionToSun &&
                           lighting.sunIlluminance == current_.sunIlluminance &&
                           lighting.directionToMoon == current_.directionToMoon &&
                           lighting.moonIlluminance == current_.moonIlluminance;
    if (unchanged) {
        return;
    }
    const auto barrier = [&](VkImageLayout from, VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                             VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
        VkImageMemoryBarrier2 image{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        image.srcStageMask = srcStage;
        image.srcAccessMask = srcAccess;
        image.dstStageMask = dstStage;
        image.dstAccessMask = dstAccess;
        image.oldLayout = from;
        image.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        image.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        image.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        image.image = cube_.handle;
        image.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, kLevels, 0, 6};
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.imageMemoryBarrierCount = 1;
        info.pImageMemoryBarriers = &image;
        vkCmdPipelineBarrier2(commands, &info);
    };
    constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;

    // The previous frame may still be reading the cube.
    barrier(VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | kCompute, 0, kCompute,
            VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    Push push{glm::vec4(lighting.directionToSun, 0),
              glm::vec4(lighting.sunIlluminance, 0),
              glm::vec4(lighting.directionToMoon, 0),
              glm::vec4(lighting.moonIlluminance, 0),
              0.0f,
              0};
    const auto dispatch = [&](std::uint32_t level) {
        const std::uint32_t groups = ((kSize >> level) + 7) / 8;
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 1, &sets_[level], 0, nullptr);
        vkCmdPushConstants(commands, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
        vkCmdDispatch(commands, groups, groups, 6);
    };
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, renderPipeline_);
    dispatch(0);
    barrier(VK_IMAGE_LAYOUT_GENERAL, kCompute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, kCompute,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, filterPipeline_);
    for (std::uint32_t level = 1; level < kLevels; ++level) {
        push.diffuse = level == kLevels - 1 ? 1 : 0;
        push.roughness = static_cast<float>(level) / static_cast<float>(kLevels - 2);
        dispatch(level);
    }
    barrier(VK_IMAGE_LAYOUT_GENERAL, kCompute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | kCompute, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    current_ = lighting;
    valid_ = true;
}

} // namespace engine

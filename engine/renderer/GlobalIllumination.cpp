#include "renderer/GlobalIllumination.h"

#include "renderer/PipelineBuilder.h"

#include "shaders/voxel_frag.h"
#include "shaders/voxel_light_comp.h"
#include "shaders/voxel_vert.h"

#include <vector>

namespace engine {
namespace {

// Must match shaders/voxels.glsl.
constexpr std::uint32_t kResolution = GlobalIllumination::kResolution;
constexpr std::uint32_t kLevels = 4;
constexpr float kFinestVoxel = 0.25f; // Metres.

// Nearby light changes are the most visible.
constexpr std::array<std::uint32_t, 8> kOrder{0, 1, 0, 2, 0, 1, 0, 3};

constexpr VkImageSubresourceRange kWhole{VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1};

} // namespace

GlobalIllumination::GlobalIllumination(const VulkanDevice& device)
    : device_(device),
      sets_(device,
            {{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE},
             {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE},
             {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE},
             {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kGrids}},
            1) {
    VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    samplerInfo.magFilter = VK_FILTER_LINEAR;
    samplerInfo.minFilter = VK_FILTER_LINEAR;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerInfo.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    samplerInfo.maxLod = VK_LOD_CLAMP_NONE;
    checkVk(vkCreateSampler(device.handle(), &samplerInfo, nullptr, &sampler_), "Creating a sampler");

    ImageDesc desc;
    desc.extent = {kResolution, kResolution};
    desc.depth = kResolution;
    desc.viewType = VK_IMAGE_VIEW_TYPE_3D;
    desc.format = VK_FORMAT_R32_UINT;
    desc.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    color_ = device.createImage(desc);
    normal_ = device.createImage(desc);
    desc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    desc.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    light_ = device.createImage(desc);
    desc.mipLevels = kLevels;
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    for (Image& image : radiance_) {
        image = device.createImage(desc);
    }

    sets_.write(0, 0, {VK_NULL_HANDLE, color_.view, VK_IMAGE_LAYOUT_GENERAL});
    sets_.write(0, 1, {VK_NULL_HANDLE, normal_.view, VK_IMAGE_LAYOUT_GENERAL});
    sets_.write(0, 2, {VK_NULL_HANDLE, light_.view, VK_IMAGE_LAYOUT_GENERAL});
    for (std::uint32_t i = 0; i < kGrids; ++i) {
        sets_.write(0, 3, {sampler_, radiance_[i].view, VK_IMAGE_LAYOUT_GENERAL}, i);
        grids_[i].w = kFinestVoxel * static_cast<float>(1u << i);
    }
}

GlobalIllumination::~GlobalIllumination() {
    vkDestroyPipeline(device_.handle(), voxelPipeline_, nullptr);
    vkDestroyPipeline(device_.handle(), lightPipeline_, nullptr);
    vkDestroySampler(device_.handle(), sampler_, nullptr);
    device_.destroyImage(color_);
    device_.destroyImage(normal_);
    device_.destroyImage(light_);
    for (Image& image : radiance_) {
        device_.destroyImage(image);
    }
}

void GlobalIllumination::createPipelines(VkPipelineLayout layout) {
    layout_ = layout;
    PipelineDesc voxel;
    voxel.vertexShader = voxel_vert;
    voxel.fragmentShader = voxel_frag;
    voxel.layout = layout;
    voxel.vertexAttributes = 3;
    voxel.dynamicCullMode = true;
    // Triangles smaller than a voxel are still noticed when they cover any of the samples.
    voxel.samples = VK_SAMPLE_COUNT_4_BIT;
    voxelPipeline_ = createPipeline(device_.handle(), voxel);
    lightPipeline_ = createComputePipeline(device_.handle(), layout, voxel_light_comp);
}

void GlobalIllumination::beginFrame(const glm::vec3& cameraPosition) {
    previousGrids_ = grids_;
    current_ = kOrder[frame_++ % kOrder.size()];
    glm::vec4& grid = grids_[current_];
    // Moves in steps of the coarsest mip level, so that the voxels stay in place in the world.
    const float step = grid.w * static_cast<float>(1u << (kLevels - 1));
    const glm::vec3 corner = glm::floor(cameraPosition / step) * step - grid.w * static_cast<float>(kResolution / 2);
    grid = glm::vec4(corner, grid.w);
}

void GlobalIllumination::update(VkCommandBuffer commands, const std::function<void(std::uint32_t)>& drawScene) {
    constexpr VkPipelineStageFlags2 kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    constexpr VkPipelineStageFlags2 kFragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    constexpr VkPipelineStageFlags2 kTransfer = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    constexpr VkAccessFlags2 kStorage = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    const auto barrier = [commands](VkPipelineStageFlags2 from, VkAccessFlags2 written, VkPipelineStageFlags2 to,
                                    VkAccessFlags2 used) {
        VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        memory.srcStageMask = from;
        memory.srcAccessMask = written;
        memory.dstStageMask = to;
        memory.dstAccessMask = used;
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.memoryBarrierCount = 1;
        info.pMemoryBarriers = &memory;
        vkCmdPipelineBarrier2(commands, &info);
    };

    if (!initialized_) {
        initialized_ = true;
        std::vector<VkImageMemoryBarrier2> images;
        const auto add = [&images](const Image& image) {
            VkImageMemoryBarrier2 layout{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            layout.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            layout.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            layout.newLayout = VK_IMAGE_LAYOUT_GENERAL;
            layout.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            layout.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            layout.image = image.handle;
            layout.subresourceRange = kWhole;
            images.push_back(layout);
        };
        add(color_);
        add(normal_);
        add(light_);
        for (const Image& image : radiance_) {
            add(image);
        }
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.imageMemoryBarrierCount = static_cast<std::uint32_t>(images.size());
        info.pImageMemoryBarriers = images.data();
        vkCmdPipelineBarrier2(commands, &info);
        constexpr VkClearColorValue kEmpty{};
        for (const Image& image : radiance_) {
            vkCmdClearColorImage(commands, image.handle, VK_IMAGE_LAYOUT_GENERAL, &kEmpty, 1, &kWhole);
        }
    }

    // The previous frame may still be reading.
    barrier(kFragment | kCompute, kStorage, kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    constexpr VkClearColorValue kNothing{};
    vkCmdClearColorImage(commands, color_.handle, VK_IMAGE_LAYOUT_GENERAL, &kNothing, 1, &kWhole);
    vkCmdClearColorImage(commands, normal_.handle, VK_IMAGE_LAYOUT_GENERAL, &kNothing, 1, &kWhole);
    barrier(kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kFragment | kCompute,
            kStorage | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea = {{0, 0}, {kResolution, kResolution}};
    rendering.layerCount = 1;
    vkCmdBeginRendering(commands, &rendering);
    const VkViewport viewport{0, 0, kResolution, kResolution, 0, 1};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &rendering.renderArea);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, voxelPipeline_);
    for (std::uint32_t axis = 0; axis < 3; ++axis) {
        drawScene(axis);
    }
    vkCmdEndRendering(commands);

    barrier(kFragment, kStorage, kCompute, kStorage);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_COMPUTE, lightPipeline_);
    vkCmdDispatch(commands, kResolution / 8, kResolution / 8, kResolution / 8);
    barrier(kCompute | kFragment, kStorage, kTransfer, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);

    const VkImage target = radiance_[current_].handle;
    VkImageCopy copy{};
    copy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.dstSubresource = copy.srcSubresource;
    copy.extent = {kResolution, kResolution, kResolution};
    vkCmdCopyImage(commands, light_.handle, VK_IMAGE_LAYOUT_GENERAL, target, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    for (std::uint32_t level = 1; level < kLevels; ++level) {
        barrier(kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kTransfer,
                VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
        const auto from = static_cast<std::int32_t>(kResolution >> (level - 1));
        const auto to = static_cast<std::int32_t>(kResolution >> level);
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1};
        blit.srcOffsets[1] = {from, from, from};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
        blit.dstOffsets[1] = {to, to, to};
        vkCmdBlitImage(commands, target, VK_IMAGE_LAYOUT_GENERAL, target, VK_IMAGE_LAYOUT_GENERAL, 1, &blit,
                       VK_FILTER_LINEAR);
    }
    barrier(kTransfer, VK_ACCESS_2_TRANSFER_WRITE_BIT, kFragment | kCompute, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    hasHistory_[current_] = true;
}

} // namespace engine

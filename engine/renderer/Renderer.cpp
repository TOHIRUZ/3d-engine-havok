#include "renderer/Renderer.h"

#include "core/Log.h"
#include "platform/Window.h"
#include "renderer/Atmosphere.h"
#include "renderer/Image.h"
#include "renderer/Bloom.h"
#include "renderer/GlobalIllumination.h"
#include "renderer/PipelineBuilder.h"
#include "renderer/SkyEnvironment.h"
#include "renderer/TextureTable.h"
#include "renderer/VolumetricFog.h"
#include "renderer/VulkanDevice.h"
#include "ui/UiLayer.h"

#include "shaders/depth_vert.h"
#include "shaders/fullscreen_vert.h"
#include "shaders/mesh_frag.h"
#include "shaders/mesh_vert.h"
#include "shaders/shadow_mask_frag.h"
#include "shaders/shadow_mask_vert.h"
#include "shaders/shadow_vert.h"
#include "shaders/sky_frag.h"
#include "shaders/tonemap_frag.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace engine {
namespace {

constexpr std::uint32_t kFramesInFlight = 2;
constexpr std::uint32_t kShadowMapSize = 2048;
constexpr std::uint32_t kCascades = 4;
// Distance from the camera that each shadow cascade reaches, in metres.
constexpr std::array<float, kCascades> kCascadeEnds{9.0f, 28.0f, 85.0f, 260.0f};
constexpr VkFormat kHdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;
constexpr VkSampleCountFlagBits kSamples = VK_SAMPLE_COUNT_4_BIT;

// Both structs must match shaders/common.glsl.
struct FrameUniforms {
    glm::mat4 viewProjection;
    std::array<glm::mat4, kCascades> shadowViewProjections;
    glm::vec4 shadowTexelSizes;
    glm::vec4 cameraPositionExposure;
    glm::vec4 cameraRight;
    glm::vec4 cameraDown;
    glm::vec4 cameraForward;
    glm::vec4 directionToLight;
    glm::vec4 lightIlluminanceFog;
    glm::vec4 directionToSun;
    glm::vec4 sunIlluminance;
    glm::vec4 directionToMoon;
    glm::vec4 moonIlluminance;
    std::array<glm::vec4, GlobalIllumination::kGrids> voxelGrids;
    std::array<glm::vec4, GlobalIllumination::kGrids> previousVoxelGrids;
    glm::uvec4 voxelUpdate;
    glm::mat4 previousViewProjection;
    glm::vec4 viewRect;
    glm::uvec4 frameIndex;
};

struct InstanceData {
    glm::mat4 model;
    glm::vec4 baseColor;
    glm::vec4 emissiveNormalScale;
    glm::vec4 surface; // Roughness, metallic, occlusion strength, alpha cutoff.
    glm::uvec4 textures; // Base color, normal, metallic-roughness, emissive.
    glm::uvec4 more;     // Occlusion texture, grid flag, alpha mode.
};

// One queued draw() call.
struct DrawItem {
    std::uint32_t mesh = 0;
    AlphaMode alphaMode = AlphaMode::Opaque;
    bool doubleSided = false;
    float distance = 0.0f;
    InstanceData instance;
};

// Neighbouring items that one instanced draw call can cover.
struct Batch {
    std::uint32_t mesh = 0;
    AlphaMode alphaMode = AlphaMode::Opaque;
    bool doubleSided = false;
    std::uint32_t firstInstance = 0;
    std::uint32_t count = 0;
};

struct TonemapPush {
    float exposure;
    std::uint32_t encodeSrgb;
};

struct GpuMesh {
    Buffer vertices;
    Buffer indices;
    std::uint32_t indexCount = 0;
};

struct FrameData {
    VkCommandPool commandPool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence finished = VK_NULL_HANDLE;
    VkSemaphore imageAvailable = VK_NULL_HANDLE;
    Buffer uniforms;
    Buffer instances;
    VkDescriptorSet descriptors = VK_NULL_HANDLE;
};

struct Transition {
    VkImage image;
    VkImageAspectFlags aspect;
    VkImageLayout from;
    VkImageLayout to;
    VkPipelineStageFlags2 srcStage;
    VkAccessFlags2 srcAccess;
    VkPipelineStageFlags2 dstStage;
    VkAccessFlags2 dstAccess;
};

void transition(VkCommandBuffer commands, std::initializer_list<Transition> transitions) {
    std::vector<VkImageMemoryBarrier2> barriers;
    for (const Transition& t : transitions) {
        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.srcStageMask = t.srcStage;
        barrier.srcAccessMask = t.srcAccess;
        barrier.dstStageMask = t.dstStage;
        barrier.dstAccessMask = t.dstAccess;
        barrier.oldLayout = t.from;
        barrier.newLayout = t.to;
        barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = t.image;
        barrier.subresourceRange = {t.aspect, 0, 1, 0, VK_REMAINING_ARRAY_LAYERS};
        barriers.push_back(barrier);
    }
    VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    info.imageMemoryBarrierCount = static_cast<std::uint32_t>(barriers.size());
    info.pImageMemoryBarriers = barriers.data();
    vkCmdPipelineBarrier2(commands, &info);
}

constexpr VkPipelineStageFlags2 kDepthStages =
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
constexpr VkAccessFlags2 kDepthAccess =
    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
constexpr VkPipelineStageFlags2 kColorStage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
constexpr VkAccessFlags2 kColorAccess =
    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;

void setViewport(VkCommandBuffer commands, const VkRect2D& area) {
    const VkViewport viewport{static_cast<float>(area.offset.x),
                              static_cast<float>(area.offset.y),
                              static_cast<float>(area.extent.width),
                              static_cast<float>(area.extent.height),
                              0.0f,
                              1.0f};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &area);
}

bool isSrgb(VkFormat format) { return format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_R8G8B8A8_SRGB; }
bool isBgra(VkFormat format) { return format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_B8G8R8A8_UNORM; }

struct ShadowCascade {
    glm::mat4 viewProjection;
    float texelSize;
};

// Covers the part of the view between two distances from the camera.
ShadowCascade fitCascade(const Camera& camera, float aspect, float from, float to, const glm::vec3& directionToLight) {
    // The bounding sphere of the view slice keeps its size when the camera turns, so shadows do too.
    const float tanY = std::tan(camera.verticalFov * 0.5f);
    const float spread = tanY * tanY * (1.0f + aspect * aspect);
    const float middle = std::min((from + to) * 0.5f * (1.0f + spread), to);
    const float radius =
        std::ceil(std::sqrt(std::max((to - middle) * (to - middle) + to * to * spread,
                                     (from - middle) * (from - middle) + from * from * spread)));

    const glm::vec3 up = std::abs(directionToLight.y) > 0.99f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    const glm::mat3 lightRotation(glm::lookAt(directionToLight, glm::vec3(0.0f), up));
    // Moving in whole texels keeps shadow edges from crawling as the camera moves.
    const float texel = 2.0f * radius / static_cast<float>(kShadowMapSize);
    glm::vec3 center = lightRotation * (camera.position + camera.forward() * middle);
    center = glm::floor(center / texel) * texel;

    // Includes tall objects between the view and the light.
    constexpr float kCasterDistance = 300.0f;
    const glm::mat4 projection =
        glm::orthoRH_ZO(center.x - radius, center.x + radius, center.y - radius, center.y + radius,
                        -center.z - radius - kCasterDistance, -center.z + radius);
    return {projection * glm::mat4(lightRotation), texel};
}

} // namespace

class Renderer::Impl {
public:
    Impl(Window& window, const RendererConfig& config)
        : window_(window), config_(config), device_(window, config.validation), textures_(device_), sky_(device_),
          gi_(device_), bloom_(device_) {
        createSwapchain();
        createLayouts();
        gi_.createPipelines(pipelineLayout_);
        fog_ = std::make_unique<VolumetricFog>(device_, setLayout_);
        createSamplers();
        ImageDesc shadowDesc;
        shadowDesc.extent = {kShadowMapSize, kShadowMapSize};
        shadowDesc.format = kDepthFormat;
        shadowDesc.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        shadowDesc.aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
        shadowDesc.layers = kCascades;
        shadowDesc.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
        shadowMap_ = device_.createImage(shadowDesc);
        for (std::uint32_t i = 0; i < kCascades; ++i) {
            cascadeViews_[i] =
                device_.createView(shadowMap_, VK_IMAGE_VIEW_TYPE_2D, {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, i, 1});
        }
        createRenderTargets();
        createFrames();
        writeTargetDescriptors();
        createPipelines();
        ui_ = std::make_unique<UiLayer>(window_, device_, swapchain_.image_format,
                                        static_cast<std::uint32_t>(swapchainImages_.size()));
        logInfo("Graphics card: " + device_.name());
    }

    ~Impl() {
        const VkDevice device = device_.handle();
        vkDeviceWaitIdle(device);
        ui_.reset();
        for (GpuMesh& mesh : meshes_) {
            device_.destroyBuffer(mesh.vertices);
            device_.destroyBuffer(mesh.indices);
        }
        fog_.reset();
        for (const VkPipeline pipeline : {depthPipeline_, shadowPipeline_, shadowMaskPipeline_, meshPipeline_,
                                          meshMaskPipeline_, meshBlendPipeline_, skyPipeline_, tonemapPipeline_}) {
            vkDestroyPipeline(device, pipeline, nullptr);
        }
        for (FrameData& frame : frames_) {
            vkDestroyCommandPool(device, frame.commandPool, nullptr);
            vkDestroyFence(device, frame.finished, nullptr);
            vkDestroySemaphore(device, frame.imageAvailable, nullptr);
            device_.destroyBuffer(frame.uniforms);
            device_.destroyBuffer(frame.instances);
        }
        destroyRenderTargets();
        for (const VkImageView view : cascadeViews_) {
            vkDestroyImageView(device, view, nullptr);
        }
        device_.destroyImage(shadowMap_);
        vkDestroySampler(device, shadowSampler_, nullptr);
        vkDestroySampler(device, linearSampler_, nullptr);
        vkDestroyDescriptorPool(device, descriptorPool_, nullptr);
        vkDestroyPipelineLayout(device, pipelineLayout_, nullptr);
        vkDestroyDescriptorSetLayout(device, setLayout_, nullptr);
        destroySwapchainObjects();
        vkb::destroy_swapchain(swapchain_);
    }

    MeshHandle createMesh(const MeshData& data) {
        const VkDeviceSize vertexBytes = data.vertices.size() * sizeof(Vertex);
        const VkDeviceSize indexBytes = data.indices.size() * sizeof(std::uint32_t);
        if (vertexBytes == 0 || indexBytes == 0) {
            throw std::invalid_argument("A mesh needs vertices and indices");
        }
        GpuMesh mesh;
        mesh.indexCount = static_cast<std::uint32_t>(data.indices.size());
        mesh.vertices = device_.createBuffer(
            vertexBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferMemory::DeviceLocal);
        mesh.indices = device_.createBuffer(
            indexBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferMemory::DeviceLocal);

        Buffer staging =
            device_.createBuffer(vertexBytes + indexBytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, BufferMemory::Upload);
        std::memcpy(staging.mapped, data.vertices.data(), vertexBytes);
        std::memcpy(static_cast<std::byte*>(staging.mapped) + vertexBytes, data.indices.data(), indexBytes);
        device_.submitAndWait([&](VkCommandBuffer commands) {
            const VkBufferCopy vertexCopy{0, 0, vertexBytes};
            const VkBufferCopy indexCopy{vertexBytes, 0, indexBytes};
            vkCmdCopyBuffer(commands, staging.handle, mesh.vertices.handle, 1, &vertexCopy);
            vkCmdCopyBuffer(commands, staging.handle, mesh.indices.handle, 1, &indexCopy);
        });
        device_.destroyBuffer(staging);

        meshes_.push_back(mesh);
        return {static_cast<std::uint32_t>(meshes_.size() - 1)};
    }

    TextureHandle createTexture(const TextureData& texture) { return {textures_.add(texture)}; }

    void draw(MeshHandle mesh, const glm::mat4& transform, const Surface& surface) {
        if (mesh.index >= meshes_.size()) {
            throw std::out_of_range("Unknown mesh");
        }
        DrawItem item;
        item.mesh = mesh.index;
        item.alphaMode = surface.alphaMode;
        item.doubleSided = surface.doubleSided;
        item.instance.model = transform;
        item.instance.baseColor = surface.baseColor;
        item.instance.emissiveNormalScale = glm::vec4(surface.emissive, surface.normalScale);
        item.instance.surface = {surface.roughness, surface.metallic, surface.occlusionStrength, surface.alphaCutoff};
        item.instance.textures = {surface.baseColorTexture.index, surface.normalTexture.index,
                                  surface.metallicRoughnessTexture.index, surface.emissiveTexture.index};
        item.instance.more = {surface.occlusionTexture.index, surface.grid ? 1 : 0,
                              static_cast<std::uint32_t>(surface.alphaMode), 0};
        items_.push_back(item);
    }

    void setGlobalIllumination(bool enabled) { globalIllumination_ = enabled; }

    void beginUi() { ui_->beginFrame(); }

    void render(const Camera& camera, const Lighting& lighting, const ViewRect& view) {
        ui_->endFrame();
        renderFrame(camera, lighting, view);
        items_.clear();
    }

    void captureNextFrame(std::filesystem::path path) { capturePath_ = std::move(path); }
    bool capturePending() const { return !capturePath_.empty(); }
    std::string deviceName() const { return device_.name(); }
    std::uint32_t validationErrorCount() const { return device_.validationErrorCount(); }

private:
    void createSwapchain() {
        const glm::ivec2 size = window_.framebufferSize();
        // The interface is drawn in sRGB values, so the preferred formats store them unchanged and
        // the tone mapping shader converts the scene.
        auto result = vkb::SwapchainBuilder(device_.bootstrapDevice(), device_.surface())
                          .set_desired_format({VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
                          .add_fallback_format({VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
                          .add_fallback_format({VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
                          .add_fallback_format({VK_FORMAT_R8G8B8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
                          .set_desired_present_mode(config_.vsync ? VK_PRESENT_MODE_FIFO_KHR : VK_PRESENT_MODE_MAILBOX_KHR)
                          .add_fallback_present_mode(VK_PRESENT_MODE_IMMEDIATE_KHR)
                          .add_fallback_present_mode(VK_PRESENT_MODE_FIFO_KHR)
                          .set_desired_extent(static_cast<std::uint32_t>(std::max(size.x, 1)),
                                              static_cast<std::uint32_t>(std::max(size.y, 1)))
                          .set_image_usage_flags(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT)
                          .set_old_swapchain(swapchain_)
                          .build();
        if (!result) {
            throw std::runtime_error("Could not create the swapchain: " + result.error().message());
        }
        destroySwapchainObjects();
        vkb::destroy_swapchain(swapchain_);
        swapchain_ = result.value();
        swapchainImages_ = swapchain_.get_images().value();
        swapchainViews_ = swapchain_.get_image_views().value();
        // One per image: presentation may still use the semaphore after the frame's fence signals.
        renderFinished_.resize(swapchainImages_.size());
        for (VkSemaphore& semaphore : renderFinished_) {
            semaphore = createSemaphore();
        }
        createdForSize_ = size;
    }

    void destroySwapchainObjects() {
        for (const VkSemaphore semaphore : renderFinished_) {
            vkDestroySemaphore(device_.handle(), semaphore, nullptr);
        }
        renderFinished_.clear();
        for (const VkImageView view : swapchainViews_) {
            vkDestroyImageView(device_.handle(), view, nullptr);
        }
        swapchainViews_.clear();
    }

    void recreateSwapchain() {
        checkVk(vkDeviceWaitIdle(device_.handle()), "Waiting for the GPU");
        const VkFormat previousFormat = swapchain_.image_format;
        createSwapchain();
        destroyRenderTargets();
        createRenderTargets();
        writeTargetDescriptors();
        if (swapchain_.image_format != previousFormat) {
            vkDestroyPipeline(device_.handle(), tonemapPipeline_, nullptr);
            createTonemapPipeline();
            ui_->setOutputFormat(swapchain_.image_format);
        }
    }

    void createRenderTargets() {
        const VkExtent2D extent = swapchain_.extent;
        sceneColor_ = device_.createImage({.extent = extent,
                                           .format = kHdrFormat,
                                           .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
                                           .samples = kSamples});
        sceneDepth_ = device_.createImage({.extent = extent,
                                           .format = kDepthFormat,
                                           .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                                           .aspect = VK_IMAGE_ASPECT_DEPTH_BIT,
                                           .samples = kSamples});
        sceneResolved_ =
            device_.createImage({.extent = extent,
                                 .format = kHdrFormat,
                                 .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT});
        bloom_.setSource(sceneResolved_);
    }

    void destroyRenderTargets() {
        device_.destroyImage(sceneColor_);
        device_.destroyImage(sceneDepth_);
        device_.destroyImage(sceneResolved_);
    }

    void createLayouts() {
        const std::array bindings{
            VkDescriptorSetLayoutBinding{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_ALL, nullptr},
            VkDescriptorSetLayoutBinding{1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
                                         VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            VkDescriptorSetLayoutBinding{2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_ALL, nullptr},
            VkDescriptorSetLayoutBinding{3, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_ALL, nullptr},
            VkDescriptorSetLayoutBinding{4, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_ALL, nullptr},
            VkDescriptorSetLayoutBinding{5, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_ALL, nullptr},
            VkDescriptorSetLayoutBinding{6, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_ALL, nullptr}};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = static_cast<std::uint32_t>(bindings.size());
        setInfo.pBindings = bindings.data();
        checkVk(vkCreateDescriptorSetLayout(device_.handle(), &setInfo, nullptr, &setLayout_),
                "Creating a descriptor set layout");

        // Tone mapping settings, then the index of the shadow cascade.
        const std::array pushRanges{
            VkPushConstantRange{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(TonemapPush)},
            VkPushConstantRange{VK_SHADER_STAGE_VERTEX_BIT, sizeof(TonemapPush), sizeof(std::uint32_t)}};
        const std::array setLayouts{setLayout_, textures_.setLayout(), gi_.setLayout()};
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = static_cast<std::uint32_t>(setLayouts.size());
        layoutInfo.pSetLayouts = setLayouts.data();
        layoutInfo.pushConstantRangeCount = static_cast<std::uint32_t>(pushRanges.size());
        layoutInfo.pPushConstantRanges = pushRanges.data();
        checkVk(vkCreatePipelineLayout(device_.handle(), &layoutInfo, nullptr, &pipelineLayout_),
                "Creating a pipeline layout");

        const std::array poolSizes{VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kFramesInFlight},
                                   VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kFramesInFlight},
                                   VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 5 * kFramesInFlight}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = kFramesInFlight;
        poolInfo.poolSizeCount = static_cast<std::uint32_t>(poolSizes.size());
        poolInfo.pPoolSizes = poolSizes.data();
        checkVk(vkCreateDescriptorPool(device_.handle(), &poolInfo, nullptr, &descriptorPool_),
                "Creating a descriptor pool");
    }

    void createSamplers() {
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = VK_FILTER_LINEAR;
        info.minFilter = VK_FILTER_LINEAR;
        info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        checkVk(vkCreateSampler(device_.handle(), &info, nullptr, &linearSampler_), "Creating a sampler");

        // Everything outside the shadow map counts as lit.
        info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
        info.compareEnable = VK_TRUE;
        info.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        checkVk(vkCreateSampler(device_.handle(), &info, nullptr, &shadowSampler_), "Creating a sampler");
    }

    void createFrames() {
        const VkDevice device = device_.handle();
        for (FrameData& frame : frames_) {
            VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            poolInfo.queueFamilyIndex = device_.queueFamily();
            checkVk(vkCreateCommandPool(device, &poolInfo, nullptr, &frame.commandPool), "Creating a command pool");
            VkCommandBufferAllocateInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            commandInfo.commandPool = frame.commandPool;
            commandInfo.commandBufferCount = 1;
            checkVk(vkAllocateCommandBuffers(device, &commandInfo, &frame.commands), "Allocating a command buffer");

            VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            checkVk(vkCreateFence(device, &fenceInfo, nullptr, &frame.finished), "Creating a fence");
            frame.imageAvailable = createSemaphore();

            VkDescriptorSetAllocateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            setInfo.descriptorPool = descriptorPool_;
            setInfo.descriptorSetCount = 1;
            setInfo.pSetLayouts = &setLayout_;
            checkVk(vkAllocateDescriptorSets(device, &setInfo, &frame.descriptors), "Allocating a descriptor set");

            frame.uniforms =
                device_.createBuffer(sizeof(FrameUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, BufferMemory::Upload);
            writeBufferDescriptor(frame, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, frame.uniforms);
            reserveInstances(frame, 1024);
        }
    }

    // Grows the frame's instance buffer. The GPU must be done with the frame.
    void reserveInstances(FrameData& frame, std::size_t count) {
        const VkDeviceSize needed = count * sizeof(InstanceData);
        if (frame.instances.size >= needed) {
            return;
        }
        const VkDeviceSize size = std::max(needed, frame.instances.size * 2);
        device_.destroyBuffer(frame.instances);
        frame.instances = device_.createBuffer(size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, BufferMemory::Upload);
        writeBufferDescriptor(frame, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, frame.instances);
    }

    void writeBufferDescriptor(const FrameData& frame, std::uint32_t binding, VkDescriptorType type,
                               const Buffer& buffer) {
        const VkDescriptorBufferInfo bufferInfo{buffer.handle, 0, VK_WHOLE_SIZE};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = frame.descriptors;
        write.dstBinding = binding;
        write.descriptorCount = 1;
        write.descriptorType = type;
        write.pBufferInfo = &bufferInfo;
        vkUpdateDescriptorSets(device_.handle(), 1, &write, 0, nullptr);
    }

    void writeTargetDescriptors() {
        const std::array images{
            VkDescriptorImageInfo{shadowSampler_, shadowMap_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            VkDescriptorImageInfo{linearSampler_, sceneResolved_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
            VkDescriptorImageInfo{sky_.sampler(), sky_.view(), VK_IMAGE_LAYOUT_GENERAL},
            fog_->result(), bloom_.result()};
        for (const FrameData& frame : frames_) {
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet = frame.descriptors;
            write.dstBinding = 2; // Continues into the following bindings, which have the same type.
            write.descriptorCount = static_cast<std::uint32_t>(images.size());
            write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo = images.data();
            vkUpdateDescriptorSets(device_.handle(), 1, &write, 0, nullptr);
        }
    }

    void createPipelines() {
        PipelineDesc shadow;
        shadow.vertexShader = shadow_vert;
        shadow.layout = pipelineLayout_;
        shadow.depthFormat = kDepthFormat;
        shadow.vertexAttributes = 1;
        shadow.dynamicCullMode = true;
        shadow.depthWrite = true;
        shadow.depthCompare = VK_COMPARE_OP_LESS;
        shadow.depthBiasConstant = 1.0f;
        shadow.depthBiasSlope = 1.5f;
        shadowPipeline_ = createPipeline(device_.handle(), shadow);
        shadow.vertexShader = shadow_mask_vert;
        shadow.fragmentShader = shadow_mask_frag;
        shadow.vertexAttributes = 3;
        shadowMaskPipeline_ = createPipeline(device_.handle(), shadow);

        PipelineDesc depth;
        depth.vertexShader = depth_vert;
        depth.layout = pipelineLayout_;
        depth.depthFormat = kDepthFormat;
        depth.samples = kSamples;
        depth.vertexAttributes = 1;
        depth.dynamicCullMode = true;
        depth.depthWrite = true;
        depth.depthCompare = VK_COMPARE_OP_GREATER; // Reversed depth, see Camera::projection.
        depthPipeline_ = createPipeline(device_.handle(), depth);

        PipelineDesc mesh;
        mesh.vertexShader = mesh_vert;
        mesh.fragmentShader = mesh_frag;
        mesh.layout = pipelineLayout_;
        mesh.colorFormat = kHdrFormat;
        mesh.depthFormat = kDepthFormat;
        mesh.samples = kSamples;
        mesh.vertexAttributes = 4;
        mesh.dynamicCullMode = true;
        mesh.depthWrite = true;
        mesh.depthCompare = VK_COMPARE_OP_GREATER_OR_EQUAL; // Equal to what the depth pass has drawn.
        meshPipeline_ = createPipeline(device_.handle(), mesh);
        mesh.alphaToCoverage = true;
        meshMaskPipeline_ = createPipeline(device_.handle(), mesh);
        mesh.alphaToCoverage = false;
        mesh.blend = true;
        mesh.depthWrite = false;
        meshBlendPipeline_ = createPipeline(device_.handle(), mesh);

        PipelineDesc sky;
        sky.vertexShader = fullscreen_vert;
        sky.fragmentShader = sky_frag;
        sky.layout = pipelineLayout_;
        sky.colorFormat = kHdrFormat;
        sky.depthFormat = kDepthFormat;
        sky.samples = kSamples;
        sky.depthCompare = VK_COMPARE_OP_EQUAL; // Only where nothing was drawn.
        skyPipeline_ = createPipeline(device_.handle(), sky);

        createTonemapPipeline();
    }

    void createTonemapPipeline() {
        PipelineDesc tonemap;
        tonemap.vertexShader = fullscreen_vert;
        tonemap.fragmentShader = tonemap_frag;
        tonemap.layout = pipelineLayout_;
        tonemap.colorFormat = swapchain_.image_format;
        tonemapPipeline_ = createPipeline(device_.handle(), tonemap);
    }

    VkSemaphore createSemaphore() const {
        VkSemaphoreCreateInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore semaphore = VK_NULL_HANDLE;
        checkVk(vkCreateSemaphore(device_.handle(), &info, nullptr, &semaphore), "Creating a semaphore");
        return semaphore;
    }

    void renderFrame(const Camera& camera, const Lighting& lighting, const ViewRect& requestedView) {
        const glm::ivec2 windowSize = window_.framebufferSize();
        if (windowSize.x == 0 || windowSize.y == 0) {
            return; // Minimized.
        }
        if (windowSize != createdForSize_) {
            recreateSwapchain();
        }

        const VkDevice device = device_.handle();
        FrameData& frame = frames_[frameIndex_];
        checkVk(vkWaitForFences(device, 1, &frame.finished, VK_TRUE, UINT64_MAX), "Waiting for a frame");

        std::uint32_t imageIndex = 0;
        const VkResult acquired = vkAcquireNextImageKHR(device, swapchain_.swapchain, UINT64_MAX, frame.imageAvailable,
                                                        VK_NULL_HANDLE, &imageIndex);
        if (acquired == VK_ERROR_OUT_OF_DATE_KHR) {
            recreateSwapchain();
            return;
        }
        if (acquired != VK_SUBOPTIMAL_KHR) {
            checkVk(acquired, "Acquiring a swapchain image");
        }
        checkVk(vkResetFences(device, 1, &frame.finished), "Resetting a fence");

        const VkRect2D view = clampView(requestedView);
        if (globalIllumination_) {
            gi_.beginFrame(camera.position);
        }
        uploadFrameData(frame, camera, lighting, view);

        Buffer capture;
        if (capturePending()) {
            const VkDeviceSize bytes = VkDeviceSize{4} * swapchain_.extent.width * swapchain_.extent.height;
            capture = device_.createBuffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferMemory::Readback);
        }

        checkVk(vkResetCommandPool(device, frame.commandPool, 0), "Resetting a command pool");
        VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        checkVk(vkBeginCommandBuffer(frame.commands, &beginInfo), "Recording commands");
        sky_.update(frame.commands, lighting);
        const std::array sets{frame.descriptors, textures_.descriptors(), gi_.descriptors()};
        vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_, 0,
                                static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
        vkCmdBindDescriptorSets(frame.commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipelineLayout_, 0,
                                static_cast<std::uint32_t>(sets.size()), sets.data(), 0, nullptr);
        if (globalIllumination_) {
            recordVoxels(frame.commands);
        }
        recordShadowPass(frame.commands);
        fog_->update(frame.commands, frame.descriptors);
        recordScenePass(frame.commands, view);
        bloom_.update(frame.commands, view);
        recordOutputPass(frame.commands, imageIndex, exposure(lighting), view);
        recordPresentTransition(frame.commands, swapchainImages_[imageIndex], capture);
        checkVk(vkEndCommandBuffer(frame.commands), "Recording commands");

        submitAndPresent(frame, imageIndex);
        frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;

        if (capture.handle) {
            saveCapture(capture);
        }
    }

    VkRect2D clampView(const ViewRect& view) const {
        const VkExtent2D full = swapchain_.extent;
        if (view.width <= 0 || view.height <= 0) {
            return {{0, 0}, full};
        }
        const int left = std::clamp(view.x, 0, static_cast<int>(full.width) - 1);
        const int top = std::clamp(view.y, 0, static_cast<int>(full.height) - 1);
        const int right = std::clamp(view.x + view.width, left + 1, static_cast<int>(full.width));
        const int bottom = std::clamp(view.y + view.height, top + 1, static_cast<int>(full.height));
        return {{left, top}, {static_cast<std::uint32_t>(right - left), static_cast<std::uint32_t>(bottom - top)}};
    }

    void uploadFrameData(FrameData& frame, const Camera& camera, const Lighting& lighting, const VkRect2D& view) {
        const float aspect = static_cast<float>(view.extent.width) / static_cast<float>(view.extent.height);
        const float tanHalfFov = std::tan(camera.verticalFov * 0.5f);
        const DirectLight light = dominantLight(lighting);
        FrameUniforms uniforms{};
        uniforms.viewProjection = camera.projection(aspect) * camera.view();
        float from = camera.nearPlane;
        for (std::uint32_t i = 0; i < kCascades; ++i) {
            const ShadowCascade cascade = fitCascade(camera, aspect, from, kCascadeEnds[i], light.direction);
            uniforms.shadowViewProjections[i] = cascade.viewProjection;
            uniforms.shadowTexelSizes[static_cast<int>(i)] = cascade.texelSize;
            from = kCascadeEnds[i];
        }
        uniforms.cameraPositionExposure = glm::vec4(camera.position, exposure(lighting));
        uniforms.cameraRight = glm::vec4(camera.right() * tanHalfFov * aspect, 0.0f);
        uniforms.cameraDown = glm::vec4(-camera.up() * tanHalfFov, 0.0f);
        uniforms.cameraForward = glm::vec4(camera.forward(), 0.0f);
        uniforms.directionToLight = glm::vec4(light.direction, lighting.fogHeight);
        uniforms.lightIlluminanceFog = glm::vec4(light.illuminance, lighting.fogDensity);
        uniforms.directionToSun = glm::vec4(lighting.directionToSun, 0.0f);
        uniforms.sunIlluminance = glm::vec4(lighting.sunIlluminance, 0.0f);
        uniforms.directionToMoon = glm::vec4(lighting.directionToMoon, 0.0f);
        uniforms.moonIlluminance = glm::vec4(lighting.moonIlluminance, 0.0f);
        uniforms.voxelGrids = gi_.grids();
        uniforms.previousVoxelGrids = gi_.previousGrids();
        uniforms.voxelUpdate = {gi_.currentGrid(), globalIllumination_ ? 1 : 0, gi_.currentHasHistory() ? 1 : 0, 0};
        uniforms.previousViewProjection = previousViewProjection_;
        previousViewProjection_ = uniforms.viewProjection;
        uniforms.viewRect = {view.offset.x, view.offset.y, view.extent.width, view.extent.height};
        uniforms.frameIndex.x = frameCount_++;
        std::memcpy(frame.uniforms.mapped, &uniforms, sizeof(uniforms));

        buildBatches(camera);
        reserveInstances(frame, items_.size());
        auto* target = static_cast<InstanceData*>(frame.instances.mapped);
        for (const DrawItem& item : items_) {
            *target++ = item.instance;
        }
    }

    static float exposure(const Lighting& lighting) { return lighting.exposure * automaticExposure(lighting); }

    // Sorts the queue so that similar items are drawn together, except for transparent ones,
    // which have to be drawn from far to near.
    void buildBatches(const Camera& camera) {
        for (DrawItem& item : items_) {
            item.distance = glm::distance(camera.position, glm::vec3(item.instance.model[3]));
        }
        std::sort(items_.begin(), items_.end(), [](const DrawItem& a, const DrawItem& b) {
            if (a.alphaMode != b.alphaMode) {
                return a.alphaMode < b.alphaMode;
            }
            if (a.alphaMode == AlphaMode::Blend) {
                return a.distance > b.distance;
            }
            return std::pair(a.doubleSided, a.mesh) < std::pair(b.doubleSided, b.mesh);
        });
        batches_.clear();
        for (std::uint32_t i = 0; i < items_.size(); ++i) {
            const DrawItem& item = items_[i];
            if (batches_.empty() || batches_.back().mesh != item.mesh || batches_.back().alphaMode != item.alphaMode ||
                batches_.back().doubleSided != item.doubleSided) {
                batches_.push_back({item.mesh, item.alphaMode, item.doubleSided, i, 0});
            }
            ++batches_.back().count;
        }
    }

    // Keeps the bound pipeline when none is given.
    void drawBatches(VkCommandBuffer commands, AlphaMode alphaMode, VkPipeline pipeline, bool cullBackFaces) {
        if (pipeline) {
            vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        }
        for (const Batch& batch : batches_) {
            if (batch.alphaMode != alphaMode) {
                continue;
            }
            const GpuMesh& mesh = meshes_[batch.mesh];
            const VkDeviceSize offset = 0;
            vkCmdSetCullMode(commands, cullBackFaces && !batch.doubleSided ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE);
            vkCmdBindVertexBuffers(commands, 0, 1, &mesh.vertices.handle, &offset);
            vkCmdBindIndexBuffer(commands, mesh.indices.handle, 0, VK_INDEX_TYPE_UINT32);
            vkCmdDrawIndexed(commands, mesh.indexCount, batch.count, 0, 0, batch.firstInstance);
        }
    }

    void recordVoxels(VkCommandBuffer commands) {
        gi_.update(commands, [&](std::uint32_t axis) {
            vkCmdPushConstants(commands, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, sizeof(TonemapPush), sizeof(axis),
                               &axis);
            drawBatches(commands, AlphaMode::Opaque, VK_NULL_HANDLE, false);
            drawBatches(commands, AlphaMode::Mask, VK_NULL_HANDLE, false);
        });
    }

    void recordShadowPass(VkCommandBuffer commands) {
        transition(commands, {{shadowMap_.handle, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                               VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                               kDepthStages, kDepthAccess}});

        for (std::uint32_t cascade = 0; cascade < kCascades; ++cascade) {
            VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            depth.imageView = cascadeViews_[cascade];
            depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
            depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            depth.clearValue.depthStencil = {1.0f, 0};
            VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
            rendering.renderArea = {{0, 0}, shadowMap_.extent};
            rendering.layerCount = 1;
            rendering.pDepthAttachment = &depth;
            vkCmdBeginRendering(commands, &rendering);
            setViewport(commands, {{0, 0}, shadowMap_.extent});
            vkCmdPushConstants(commands, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT, sizeof(TonemapPush),
                               sizeof(cascade), &cascade);
            // Transparent surfaces let the light through.
            drawBatches(commands, AlphaMode::Opaque, shadowPipeline_, false);
            drawBatches(commands, AlphaMode::Mask, shadowMaskPipeline_, false);
            vkCmdEndRendering(commands);
        }

        transition(commands, {{shadowMap_.handle, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kDepthStages,
                               VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT}});
    }

    void recordScenePass(VkCommandBuffer commands, const VkRect2D& view) {
        transition(commands,
                   {{sceneColor_.handle, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kColorStage, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                     kColorStage, kColorAccess},
                    {sceneResolved_.handle, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, kColorStage,
                     kColorAccess},
                    {sceneDepth_.handle, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                     VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, kDepthStages,
                     VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, kDepthStages, kDepthAccess}});

        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = sceneColor_.view;
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        color.resolveImageView = sceneResolved_.view;
        color.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        depth.imageView = sceneDepth_.view;
        depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        depth.clearValue.depthStencil = {0.0f, 0};
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea = view;
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &color;
        rendering.pDepthAttachment = &depth;
        vkCmdBeginRendering(commands, &rendering);
        setViewport(commands, view);
        // Drawing the depth first saves shading what is hidden.
        drawBatches(commands, AlphaMode::Opaque, depthPipeline_, true);
        drawBatches(commands, AlphaMode::Opaque, meshPipeline_, true);
        drawBatches(commands, AlphaMode::Mask, meshMaskPipeline_, true);
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, skyPipeline_);
        vkCmdDraw(commands, 3, 1, 0, 0);
        drawBatches(commands, AlphaMode::Blend, meshBlendPipeline_, true);
        vkCmdEndRendering(commands);

        transition(commands, {{sceneResolved_.handle, VK_IMAGE_ASPECT_COLOR_BIT,
                               VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                               kColorStage, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                               VK_ACCESS_2_SHADER_SAMPLED_READ_BIT}});
    }

    // Tone maps the scene into its rectangle and draws the interface over it.
    void recordOutputPass(VkCommandBuffer commands, std::uint32_t imageIndex, float exposure, const VkRect2D& view) {
        // The source stage matches the wait stage of the acquire semaphore in submitAndPresent().
        transition(commands, {{swapchainImages_[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                               VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kColorStage, 0, kColorStage, kColorAccess}});

        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = swapchainViews_[imageIndex];
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea = {{0, 0}, swapchain_.extent};
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &color;
        vkCmdBeginRendering(commands, &rendering);
        setViewport(commands, view);
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, tonemapPipeline_);
        const TonemapPush push{exposure, isSrgb(swapchain_.image_format) ? 0u : 1u};
        vkCmdPushConstants(commands, pipelineLayout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
        vkCmdDraw(commands, 3, 1, 0, 0);
        ui_->record(commands);
        vkCmdEndRendering(commands);
    }

    // Also copies the image into the capture buffer when there is one.
    void recordPresentTransition(VkCommandBuffer commands, VkImage image, const Buffer& capture) {
        if (!capture.handle) {
            transition(commands, {{image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                   VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, kColorStage, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                                   kColorStage, 0}});
            return;
        }
        transition(commands, {{image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, kColorStage, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                               VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT}});
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {swapchain_.extent.width, swapchain_.extent.height, 1};
        vkCmdCopyImageToBuffer(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, capture.handle, 1, &copy);

        VkBufferMemoryBarrier2 toHost{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
        toHost.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        toHost.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        toHost.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        toHost.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        toHost.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toHost.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toHost.buffer = capture.handle;
        toHost.size = VK_WHOLE_SIZE;
        VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        info.bufferMemoryBarrierCount = 1;
        info.pBufferMemoryBarriers = &toHost;
        vkCmdPipelineBarrier2(commands, &info);

        transition(commands, {{image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_COPY_BIT, 0,
                               VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0}});
    }

    void submitAndPresent(FrameData& frame, std::uint32_t imageIndex) {
        VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        wait.semaphore = frame.imageAvailable;
        wait.stageMask = kColorStage;
        VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
        signal.semaphore = renderFinished_[imageIndex];
        signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        VkCommandBufferSubmitInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        commandInfo.commandBuffer = frame.commands;
        VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        submit.waitSemaphoreInfoCount = 1;
        submit.pWaitSemaphoreInfos = &wait;
        submit.commandBufferInfoCount = 1;
        submit.pCommandBufferInfos = &commandInfo;
        submit.signalSemaphoreInfoCount = 1;
        submit.pSignalSemaphoreInfos = &signal;
        checkVk(vkQueueSubmit2(device_.queue(), 1, &submit, frame.finished), "Submitting a frame");

        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.waitSemaphoreCount = 1;
        present.pWaitSemaphores = &renderFinished_[imageIndex];
        present.swapchainCount = 1;
        present.pSwapchains = &swapchain_.swapchain;
        present.pImageIndices = &imageIndex;
        const VkResult presented = vkQueuePresentKHR(device_.queue(), &present);
        if (presented == VK_ERROR_OUT_OF_DATE_KHR || presented == VK_SUBOPTIMAL_KHR) {
            createdForSize_ = {}; // Recreates the swapchain on the next frame.
        } else {
            checkVk(presented, "Presenting a frame");
        }
    }

    void saveCapture(Buffer& capture) {
        checkVk(vkDeviceWaitIdle(device_.handle()), "Waiting for the GPU");
        device_.invalidate(capture);
        writeBmp(capturePath_, swapchain_.extent.width, swapchain_.extent.height,
                 {static_cast<const std::uint8_t*>(capture.mapped), static_cast<std::size_t>(capture.size)},
                 isBgra(swapchain_.image_format));
        logInfo("Saved " + capturePath_.string());
        capturePath_.clear();
        device_.destroyBuffer(capture);
    }

    Window& window_;
    RendererConfig config_;
    VulkanDevice device_;
    TextureTable textures_;
    SkyEnvironment sky_;
    GlobalIllumination gi_;
    Bloom bloom_;
    std::unique_ptr<VolumetricFog> fog_;
    bool globalIllumination_ = true;
    glm::mat4 previousViewProjection_{1.0f};
    std::uint32_t frameCount_ = 0;

    vkb::Swapchain swapchain_;
    std::vector<VkImage> swapchainImages_;
    std::vector<VkImageView> swapchainViews_;
    std::vector<VkSemaphore> renderFinished_;
    glm::ivec2 createdForSize_{0};

    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptorPool_ = VK_NULL_HANDLE;
    VkSampler linearSampler_ = VK_NULL_HANDLE;
    VkSampler shadowSampler_ = VK_NULL_HANDLE;
    VkPipeline depthPipeline_ = VK_NULL_HANDLE;
    VkPipeline shadowPipeline_ = VK_NULL_HANDLE;
    VkPipeline shadowMaskPipeline_ = VK_NULL_HANDLE;
    VkPipeline meshPipeline_ = VK_NULL_HANDLE;
    VkPipeline meshMaskPipeline_ = VK_NULL_HANDLE;
    VkPipeline meshBlendPipeline_ = VK_NULL_HANDLE;
    VkPipeline skyPipeline_ = VK_NULL_HANDLE;
    VkPipeline tonemapPipeline_ = VK_NULL_HANDLE;

    Image shadowMap_; // One layer per cascade.
    std::array<VkImageView, kCascades> cascadeViews_{};
    Image sceneColor_;
    Image sceneDepth_;
    Image sceneResolved_;

    std::array<FrameData, kFramesInFlight> frames_;
    std::uint32_t frameIndex_ = 0;

    std::vector<GpuMesh> meshes_;
    std::vector<DrawItem> items_;
    std::vector<Batch> batches_;
    std::filesystem::path capturePath_;
    std::unique_ptr<UiLayer> ui_;
};

Renderer::Renderer(Window& window, const RendererConfig& config) : impl_(std::make_unique<Impl>(window, config)) {}
Renderer::~Renderer() = default;

MeshHandle Renderer::createMesh(const MeshData& data) { return impl_->createMesh(data); }
TextureHandle Renderer::createTexture(const TextureData& texture) { return impl_->createTexture(texture); }
void Renderer::draw(MeshHandle mesh, const glm::mat4& transform, const Surface& surface) {
    impl_->draw(mesh, transform, surface);
}
void Renderer::setGlobalIllumination(bool enabled) { impl_->setGlobalIllumination(enabled); }
void Renderer::beginUi() { impl_->beginUi(); }
void Renderer::render(const Camera& camera, const Lighting& lighting, const ViewRect& view) {
    impl_->render(camera, lighting, view);
}
void Renderer::captureNextFrame(std::filesystem::path path) { impl_->captureNextFrame(std::move(path)); }
bool Renderer::capturePending() const { return impl_->capturePending(); }
std::string Renderer::deviceName() const { return impl_->deviceName(); }
std::uint32_t Renderer::validationErrorCount() const { return impl_->validationErrorCount(); }

} // namespace engine

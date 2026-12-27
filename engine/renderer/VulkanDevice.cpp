#include "renderer/VulkanDevice.h"

#include "core/Log.h"
#include "platform/Window.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <stdexcept>

namespace engine {
namespace {

VKAPI_ATTR VkBool32 VKAPI_CALL onValidationMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                   VkDebugUtilsMessageTypeFlagsEXT,
                                                   const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        ++*static_cast<std::atomic<std::uint32_t>*>(user);
        logError(data->pMessage);
    } else {
        logWarning(data->pMessage);
    }
    return VK_FALSE;
}

template <typename T>
T take(vkb::Result<T> result, const std::string& what) {
    if (!result) {
        std::string message = what + ": " + result.error().message();
        for (const std::string& reason : result.detailed_failure_reasons()) {
            message += "\n  " + reason;
        }
        throw std::runtime_error(message);
    }
    return std::move(result.value());
}

} // namespace

void checkVk(VkResult result, const char* operation) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::string(operation) + " failed with VkResult " +
                                 std::to_string(static_cast<int>(result)));
    }
}

VulkanDevice::VulkanDevice(const Window& window, bool enableValidation) {
    try {
        checkVk(volkInitialize(), "Loading Vulkan");

        const auto extensions = Window::requiredVulkanExtensions();
        vkb::InstanceBuilder instanceBuilder(vkGetInstanceProcAddr);
        instanceBuilder.set_app_name("Engine").require_api_version(1, 3).enable_extensions(extensions);
        if (enableValidation) {
            const auto system = take(vkb::SystemInfo::get_system_info(vkGetInstanceProcAddr), "Querying Vulkan");
            if (system.validation_layers_available) {
                instanceBuilder.enable_validation_layers()
                    .set_debug_callback(onValidationMessage)
                    .set_debug_callback_user_data_pointer(&validationErrors_);
            } else {
                logWarning("Validation was requested, but the Vulkan validation layers are not installed");
            }
        }
        instance_ = take(instanceBuilder.build(), "Could not create a Vulkan 1.3 instance");
        volkLoadInstanceOnly(instance_.instance);

        checkVk(glfwCreateWindowSurface(instance_.instance, window.handle(), nullptr, &surface_),
                "Creating the window surface");

        VkPhysicalDeviceFeatures features10{};
        features10.fragmentStoresAndAtomics = VK_TRUE; // Turning the scene into voxels.
        VkPhysicalDeviceVulkan13Features features13{};
        features13.dynamicRendering = VK_TRUE;
        features13.synchronization2 = VK_TRUE;
        features13.shaderDemoteToHelperInvocation = VK_TRUE; // How the compiler translates discard.
        VkPhysicalDeviceVulkan12Features features12{};
        features12.descriptorIndexing = VK_TRUE;
        features12.runtimeDescriptorArray = VK_TRUE;
        features12.descriptorBindingPartiallyBound = VK_TRUE;
        features12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
        features12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
        auto physicalDevice = take(vkb::PhysicalDeviceSelector(instance_, surface_)
                                             .set_minimum_version(1, 3)
                                             .set_required_features(features10)
                                             .set_required_features_13(features13)
                                             .set_required_features_12(features12)
                                             .prefer_gpu_device_type(vkb::PreferredDeviceType::discrete)
                                             .select(),
                                         "No suitable graphics card. Vulkan 1.3 is required, try updating the driver");
        VkPhysicalDeviceFeatures anisotropy{};
        anisotropy.samplerAnisotropy = VK_TRUE;
        if (physicalDevice.enable_features_if_present(anisotropy)) {
            maxAnisotropy_ = physicalDevice.properties.limits.maxSamplerAnisotropy;
        }
        device_ = take(vkb::DeviceBuilder(physicalDevice).build(), "Could not create the Vulkan device");
        volkLoadDevice(device_.device);
        // The selector only accepts devices whose graphics queue exists; presenting from the same
        // queue is what every desktop driver supports.
        queue_ = take(device_.get_queue(vkb::QueueType::graphics), "No graphics queue");
        queueFamily_ = take(device_.get_queue_index(vkb::QueueType::graphics), "No graphics queue");
        VkBool32 canPresent = VK_FALSE;
        checkVk(vkGetPhysicalDeviceSurfaceSupportKHR(physicalDevice.physical_device, queueFamily_, surface_, &canPresent),
                "Checking presentation support");
        if (!canPresent) {
            throw std::runtime_error("The graphics queue cannot present to the window");
        }

        VmaVulkanFunctions functions{};
        functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
        functions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
        VmaAllocatorCreateInfo allocatorInfo{};
        allocatorInfo.instance = instance_.instance;
        allocatorInfo.physicalDevice = physicalDevice.physical_device;
        allocatorInfo.device = device_.device;
        allocatorInfo.vulkanApiVersion = VK_API_VERSION_1_3;
        allocatorInfo.pVulkanFunctions = &functions;
        checkVk(vmaCreateAllocator(&allocatorInfo, &allocator_), "Creating the memory allocator");

        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        poolInfo.queueFamilyIndex = queueFamily_;
        checkVk(vkCreateCommandPool(device_.device, &poolInfo, nullptr, &transferPool_), "Creating a command pool");
    } catch (...) {
        release();
        throw;
    }
}

VulkanDevice::~VulkanDevice() { release(); }

void VulkanDevice::release() {
    if (transferPool_) {
        vkDestroyCommandPool(device_.device, transferPool_, nullptr);
    }
    if (allocator_) {
        vmaDestroyAllocator(allocator_);
    }
    if (device_.device) {
        vkb::destroy_device(device_);
    }
    if (surface_) {
        vkb::destroy_surface(instance_, surface_);
    }
    if (instance_.instance) {
        vkb::destroy_instance(instance_);
    }
}

Buffer VulkanDevice::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, BufferMemory memory) const {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = usage;
    VmaAllocationCreateInfo allocationInfo{};
    allocationInfo.usage = VMA_MEMORY_USAGE_AUTO;
    if (memory == BufferMemory::Upload) {
        // Coherent, so that writes through the mapped pointer need no flush.
        allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
        allocationInfo.requiredFlags = VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    } else if (memory == BufferMemory::Readback) {
        allocationInfo.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT;
    }
    Buffer buffer;
    VmaAllocationInfo result{};
    checkVk(vmaCreateBuffer(allocator_, &info, &allocationInfo, &buffer.handle, &buffer.allocation, &result),
            "Creating a buffer");
    buffer.mapped = result.pMappedData;
    buffer.size = size;
    return buffer;
}

void VulkanDevice::destroyBuffer(Buffer& buffer) const {
    vmaDestroyBuffer(allocator_, buffer.handle, buffer.allocation);
    buffer = {};
}

void VulkanDevice::invalidate(const Buffer& buffer) const {
    checkVk(vmaInvalidateAllocation(allocator_, buffer.allocation, 0, VK_WHOLE_SIZE), "Reading back a buffer");
}

Image VulkanDevice::createImage(const ImageDesc& desc) const {
    Image image;
    image.format = desc.format;
    image.extent = desc.extent;

    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.flags = desc.viewType == VK_IMAGE_VIEW_TYPE_CUBE ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    info.imageType = desc.viewType == VK_IMAGE_VIEW_TYPE_3D ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    info.format = desc.format;
    info.extent = {desc.extent.width, desc.extent.height, desc.depth};
    info.mipLevels = desc.mipLevels;
    info.arrayLayers = desc.layers;
    info.samples = desc.samples;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = desc.usage;
    VmaAllocationCreateInfo allocationInfo{};
    allocationInfo.usage = VMA_MEMORY_USAGE_AUTO;
    constexpr VkImageUsageFlags kTargetUsage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if (desc.usage & kTargetUsage) {
        allocationInfo.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    }
    checkVk(vmaCreateImage(allocator_, &info, &allocationInfo, &image.handle, &image.allocation, nullptr),
            "Creating an image");
    image.view = createView(image, desc.viewType, {desc.aspect, 0, desc.mipLevels, 0, desc.layers});
    return image;
}

VkImageView VulkanDevice::createView(const Image& image, VkImageViewType type,
                                     const VkImageSubresourceRange& range) const {
    VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    info.image = image.handle;
    info.viewType = type;
    info.format = image.format;
    info.subresourceRange = range;
    VkImageView view = VK_NULL_HANDLE;
    checkVk(vkCreateImageView(device_.device, &info, nullptr, &view), "Creating an image view");
    return view;
}

void VulkanDevice::destroyImage(Image& image) const {
    vkDestroyImageView(device_.device, image.view, nullptr);
    vmaDestroyImage(allocator_, image.handle, image.allocation);
    image = {};
}

void VulkanDevice::submitAndWait(const std::function<void(VkCommandBuffer)>& record) const {
    VkCommandBufferAllocateInfo allocateInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocateInfo.commandPool = transferPool_;
    allocateInfo.commandBufferCount = 1;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    checkVk(vkAllocateCommandBuffers(device_.device, &allocateInfo, &commands), "Allocating a command buffer");

    VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    checkVk(vkBeginCommandBuffer(commands, &beginInfo), "Recording commands");
    record(commands);
    checkVk(vkEndCommandBuffer(commands), "Recording commands");

    VkCommandBufferSubmitInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    commandInfo.commandBuffer = commands;
    VkSubmitInfo2 submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submitInfo.commandBufferInfoCount = 1;
    submitInfo.pCommandBufferInfos = &commandInfo;
    checkVk(vkQueueSubmit2(queue_, 1, &submitInfo, VK_NULL_HANDLE), "Submitting commands");
    checkVk(vkQueueWaitIdle(queue_), "Waiting for the GPU");
    vkFreeCommandBuffers(device_.device, transferPool_, 1, &commands);
}

} // namespace engine

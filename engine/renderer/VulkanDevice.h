#pragma once

#include <volk.h>

#include <VkBootstrap.h>
#include <vk_mem_alloc.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace engine {

class Window;

// Throws std::runtime_error naming the operation when a Vulkan call fails.
void checkVk(VkResult result, const char* operation);

struct Buffer {
    VkBuffer handle = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    void* mapped = nullptr; // Set for host-visible buffers.
    VkDeviceSize size = 0;
};

struct Image {
    VkImage handle = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
};

struct ImageDesc {
    VkExtent2D extent{};
    std::uint32_t depth = 1; // More than one for VK_IMAGE_VIEW_TYPE_3D.
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageUsageFlags usage = 0;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    std::uint32_t mipLevels = 1;
    std::uint32_t layers = 1;
    VkImageViewType viewType = VK_IMAGE_VIEW_TYPE_2D; // Of Image::view, which covers everything.
};

enum class BufferMemory { DeviceLocal, Upload, Readback };

// Owns the instance, surface, logical device, graphics queue and memory allocator.
class VulkanDevice {
public:
    VulkanDevice(const Window& window, bool enableValidation);
    ~VulkanDevice();
    VulkanDevice(const VulkanDevice&) = delete;
    VulkanDevice& operator=(const VulkanDevice&) = delete;

    VkDevice handle() const { return device_.device; }
    const vkb::Device& bootstrapDevice() const { return device_; }
    VkInstance instance() const { return instance_.instance; }
    VkPhysicalDevice physicalDevice() const { return device_.physical_device.physical_device; }
    VkSurfaceKHR surface() const { return surface_; }
    VkQueue queue() const { return queue_; }
    std::uint32_t queueFamily() const { return queueFamily_; }
    std::string name() const { return device_.physical_device.name; }
    // Zero when the device cannot filter anisotropically.
    float maxAnisotropy() const { return maxAnisotropy_; }
    std::uint32_t validationErrorCount() const { return validationErrors_; }

    Buffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage, BufferMemory memory) const;
    void destroyBuffer(Buffer& buffer) const;
    // Makes GPU writes to a Readback buffer visible to the CPU.
    void invalidate(const Buffer& buffer) const;

    Image createImage(const ImageDesc& desc) const;
    // For images with several mip levels or layers, which need more than the view in Image.
    VkImageView createView(const Image& image, VkImageViewType type, const VkImageSubresourceRange& range) const;
    void destroyImage(Image& image) const;

    // Records and submits commands, then waits for them. For loading, not for per-frame work.
    void submitAndWait(const std::function<void(VkCommandBuffer)>& record) const;

private:
    void release();

    vkb::Instance instance_;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    vkb::Device device_;
    VkQueue queue_ = VK_NULL_HANDLE;
    std::uint32_t queueFamily_ = 0;
    float maxAnisotropy_ = 0.0f;
    VmaAllocator allocator_ = VK_NULL_HANDLE;
    VkCommandPool transferPool_ = VK_NULL_HANDLE;
    std::atomic<std::uint32_t> validationErrors_ = 0;
};

} // namespace engine

#pragma once

#include "renderer/DescriptorSets.h"

#include <glm/glm.hpp>

#include <array>
#include <functional>

namespace engine {

// Light that bounces between surfaces. The scene around the camera is turned into voxels, in
// nested grids that double their size, and every voxel stores the light that leaves it. Shaders
// gather that light with wide cones, see shaders/voxels.glsl. One grid is renewed per frame.
class GlobalIllumination {
public:
    static constexpr std::uint32_t kGrids = 4;
    static constexpr std::uint32_t kResolution = 128; // Voxels along each side of a grid.

    explicit GlobalIllumination(const VulkanDevice& device);
    ~GlobalIllumination();
    GlobalIllumination(const GlobalIllumination&) = delete;
    GlobalIllumination& operator=(const GlobalIllumination&) = delete;

    // The pipeline layout has the frame's descriptors, the materials and this class's set.
    void createPipelines(VkPipelineLayout layout);

    // Chooses what to renew in this frame. Call before reading the grids below.
    void beginFrame(const glm::vec3& cameraPosition);
    // Lowest corner and size of a voxel.
    const std::array<glm::vec4, kGrids>& grids() const { return grids_; }
    // The same for what the images held before this frame.
    const std::array<glm::vec4, kGrids>& previousGrids() const { return previousGrids_; }
    std::uint32_t currentGrid() const { return current_; }
    bool currentHasHistory() const { return hasHistory_[current_]; }

    // drawScene() is called once per axis (0 to 2) and draws everything along that axis.
    void update(VkCommandBuffer commands, const std::function<void(std::uint32_t)>& drawScene);

    VkDescriptorSetLayout setLayout() const { return sets_.layout(); }
    VkDescriptorSet descriptors() const { return sets_[0]; }

private:
    const VulkanDevice& device_;
    DescriptorSets sets_;
    VkSampler sampler_ = VK_NULL_HANDLE;
    Image color_;
    Image normal_;
    Image light_; // The renewed grid, before it is copied to its place.
    std::array<Image, kGrids> radiance_;
    VkPipelineLayout layout_ = VK_NULL_HANDLE; // Not owned.
    VkPipeline voxelPipeline_ = VK_NULL_HANDLE;
    VkPipeline lightPipeline_ = VK_NULL_HANDLE;

    std::array<glm::vec4, kGrids> grids_{};
    std::array<glm::vec4, kGrids> previousGrids_{};
    std::array<bool, kGrids> hasHistory_{};
    std::uint32_t current_ = 0;
    std::uint32_t frame_ = 0;
    bool initialized_ = false;
};

} // namespace engine

#pragma once

#include <volk.h>

#include <cstdint>
#include <span>

namespace engine {

struct PipelineDesc {
    std::span<const std::uint32_t> vertexShader;
    std::span<const std::uint32_t> fragmentShader; // Empty for depth-only passes.
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkFormat colorFormat = VK_FORMAT_UNDEFINED;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    int vertexAttributes = 0; // How many engine::Vertex members the shader reads, in order.
    bool dynamicCullMode = false; // Otherwise nothing is culled.
    bool blend = false;           // Ordinary alpha blending.
    bool alphaToCoverage = false;
    bool depthWrite = false;
    VkCompareOp depthCompare = VK_COMPARE_OP_ALWAYS;
    float depthBiasConstant = 0.0f;
    float depthBiasSlope = 0.0f;
};

// Viewport and scissor are dynamic.
VkPipeline createPipeline(VkDevice device, const PipelineDesc& desc);
VkPipeline createComputePipeline(VkDevice device, VkPipelineLayout layout, std::span<const std::uint32_t> shader);

} // namespace engine

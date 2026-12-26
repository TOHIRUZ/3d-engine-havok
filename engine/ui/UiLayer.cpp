#include "ui/UiLayer.h"

#include "platform/Window.h"
#include "renderer/VulkanDevice.h"
#include "ui/font.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>

#include <algorithm>
#include <stdexcept>

namespace engine {
namespace {

void applyStyle(float scale) {
    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 4.0f;
    style.FrameRounding = 3.0f;
    style.GrabRounding = 3.0f;
    style.PopupRounding = 4.0f;
    style.WindowBorderSize = 0.0f;
    style.FramePadding = {7.0f, 4.0f};
    style.ItemSpacing = {8.0f, 6.0f};
    style.Colors[ImGuiCol_WindowBg] = {0.11f, 0.12f, 0.13f, 1.0f};
    style.Colors[ImGuiCol_MenuBarBg] = {0.08f, 0.09f, 0.10f, 1.0f};
    style.Colors[ImGuiCol_FrameBg] = {0.19f, 0.21f, 0.23f, 1.0f};
    style.Colors[ImGuiCol_Header] = {0.80f, 0.45f, 0.10f, 0.45f};
    style.Colors[ImGuiCol_HeaderHovered] = {0.80f, 0.45f, 0.10f, 0.65f};
    style.Colors[ImGuiCol_HeaderActive] = {0.80f, 0.45f, 0.10f, 0.85f};
    style.Colors[ImGuiCol_ModalWindowDimBg] = {0.0f, 0.0f, 0.0f, 0.5f};
    style.ScaleAllSizes(scale);
    style.FontSizeBase = 16.0f;
    style.FontScaleDpi = scale;
}

} // namespace

UiLayer::UiLayer(const Window& window, const VulkanDevice& device, VkFormat outputFormat, std::uint32_t swapchainImages)
    : outputFormat_(outputFormat) {
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.Fonts->AddFontFromMemoryCompressedTTF(ui_font_compressed_data, ui_font_compressed_size);
    float scale = 1.0f;
    glfwGetWindowContentScale(window.handle(), &scale, nullptr);
    applyStyle(std::max(scale, 1.0f));

    ImGui_ImplGlfw_InitForVulkan(window.handle(), true);
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_3;
    info.Instance = device.instance();
    info.PhysicalDevice = device.physicalDevice();
    info.Device = device.handle();
    info.QueueFamily = device.queueFamily();
    info.Queue = device.queue();
    info.DescriptorPoolSize = 64;
    info.MinImageCount = 2;
    info.ImageCount = std::max(swapchainImages, 2u);
    info.UseDynamicRendering = true;
    info.MinAllocationSize = 1024 * 1024;
    info.CheckVkResultFn = [](VkResult result) { checkVk(result, "Drawing the interface"); };
    VkPipelineRenderingCreateInfo& rendering = info.PipelineInfoMain.PipelineRenderingCreateInfo;
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &outputFormat_;
    if (!ImGui_ImplVulkan_Init(&info)) {
        throw std::runtime_error("Could not start the user interface");
    }
}

UiLayer::~UiLayer() {
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void UiLayer::beginFrame() {
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    frameStarted_ = true;
}

void UiLayer::endFrame() {
    if (frameStarted_) {
        ImGui::Render();
    }
    frameReady_ = frameStarted_;
    frameStarted_ = false;
}

void UiLayer::record(VkCommandBuffer commands) {
    if (frameReady_) {
        ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), commands);
    }
}

void UiLayer::setOutputFormat(VkFormat format) {
    outputFormat_ = format;
    ImGui_ImplVulkan_PipelineInfo info{};
    info.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    info.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineRenderingCreateInfo.pColorAttachmentFormats = &outputFormat_;
    ImGui_ImplVulkan_CreateMainPipeline(&info);
}

} // namespace engine

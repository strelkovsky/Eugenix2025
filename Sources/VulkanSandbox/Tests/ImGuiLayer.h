#pragma once

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>
#include <backends/imgui_impl_vulkan.h>
#include "Render/Vulkan/Result.h"

namespace Eugenix::Vulkan
{
    // Keep the GLFW callbacks and ImGui state alive while the swapchain is rebuilt.
    class ImGuiLayer
    {
      public:
        ImGuiLayer() = default;
        ImGuiLayer(const ImGuiLayer&) = delete;
        ImGuiLayer& operator=(const ImGuiLayer&) = delete;

        Result<> initialize(GLFWwindow* window)
        {
            _context = ImGui::CreateContext();
            ImGui::GetIO().IniFilename = nullptr;
            _glfw = ImGui_ImplGlfw_InitForVulkan(window, true);
            if (!_glfw)
                return fail(ErrorKind::Initialization, "ImGui GLFW initialization failed");
            return {};
        }

        Result<> attach(VkInstance instance, VkPhysicalDevice gpu, VkDevice device, uint32_t family,
                        VkQueue queue, VkFormat format, uint32_t imageCount, uint32_t apiVersion,
                        VkRenderPass pass, VkPipelineCache cache)
        {
            if (imageCount < 2)
                return fail(ErrorKind::Unsupported, "ImGui requires at least two swapchain images");
            _format = format;
            ImGui_ImplVulkan_InitInfo info{};
            info.ApiVersion = apiVersion;
            info.Instance = instance;
            info.PhysicalDevice = gpu;
            info.Device = device;
            info.PipelineCache = cache;
            info.QueueFamily = family;
            info.Queue = queue;
            info.MinImageCount = 2;
            info.ImageCount = imageCount;
            info.DescriptorPoolSize = 32;
            info.RenderPass = pass;
            info.UseDynamicRendering = pass == VK_NULL_HANDLE;
            if (info.UseDynamicRendering)
            {
                auto& rendering = info.PipelineRenderingCreateInfo;
                rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
                rendering.colorAttachmentCount = 1;
                rendering.pColorAttachmentFormats = &_format;
            }
            _vulkan = ImGui_ImplVulkan_Init(&info);
            if (!_vulkan)
                return fail(ErrorKind::Initialization, "ImGui Vulkan initialization failed");
            return {};
        }

        template <class Controls> Result<> update(Controls controls)
        {
            ImGui_ImplVulkan_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            auto result = controls();
            if (result)
                ImGui::Render();
            else
                ImGui::EndFrame();
            return result;
        }

        // Preview captures still run controls, since some samples update simulation there.
        bool visible = true;

        void draw(VkCommandBuffer cmd)
        {
            if (visible)
                ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd);
        }

        void detach()
        {
            if (_vulkan)
                ImGui_ImplVulkan_Shutdown();
            _vulkan = false;
        }

        void shutdown()
        {
            detach();
            if (_glfw)
                ImGui_ImplGlfw_Shutdown();
            _glfw = false;
            if (_context)
                ImGui::DestroyContext(_context);
            _context = nullptr;
        }

      private:
        ImGuiContext* _context{};
        VkFormat _format{};
        bool _glfw{}, _vulkan{};
    };
} // namespace Eugenix::Vulkan

#pragma once

#include <cstdint>
#include <vulkan/vulkan.h>

namespace Eugenix::Vulkan
{
    // One primary command buffer is recorded at a time by VulkanSampleApp.
    class DebugUtils
    {
      public:
        void initialize(VkInstance instance, VkDevice device)
        {
            _device = device;
            _name = reinterpret_cast<PFN_vkSetDebugUtilsObjectNameEXT>(
                vkGetInstanceProcAddr(instance, "vkSetDebugUtilsObjectNameEXT"));
            _begin = reinterpret_cast<PFN_vkCmdBeginDebugUtilsLabelEXT>(
                vkGetInstanceProcAddr(instance, "vkCmdBeginDebugUtilsLabelEXT"));
            _end = reinterpret_cast<PFN_vkCmdEndDebugUtilsLabelEXT>(
                vkGetInstanceProcAddr(instance, "vkCmdEndDebugUtilsLabelEXT"));
        }

        bool namesEnabled() const { return _name != nullptr; }

        template<class Handle>
        void name(VkObjectType type, Handle handle, const char* text) const
        {
            if (!_name || !handle)
                return;
            VkDebugUtilsObjectNameInfoEXT info{VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT};
            info.objectType = type;
            info.objectHandle = reinterpret_cast<uint64_t>(handle);
            info.pObjectName = text;
            _name(_device, &info);
        }

        void pass(VkCommandBuffer cmd, const char* text)
        {
            if (!_begin || !_end)
                return;
            endPass(cmd);
            VkDebugUtilsLabelEXT label{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT};
            label.pLabelName = text;
            label.color[0] = 0.18f;
            label.color[1] = 0.58f;
            label.color[2] = 0.85f;
            label.color[3] = 1.f;
            _begin(cmd, &label);
            _inside = true;
        }

        void endPass(VkCommandBuffer cmd)
        {
            if (_inside)
            {
                _end(cmd);
                _inside = false;
            }
        }

      private:
        VkDevice _device{};
        PFN_vkSetDebugUtilsObjectNameEXT _name{};
        PFN_vkCmdBeginDebugUtilsLabelEXT _begin{};
        PFN_vkCmdEndDebugUtilsLabelEXT _end{};
        bool _inside{};
    };
}

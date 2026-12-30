#pragma once

#include "ShaderReflection.h"
#include <filesystem>
#include <map>
#include <memory>
#include <set>

namespace Eugenix::Vulkan
{
    struct VulkanDeviceInfo;

    class ShaderModule
    {
      public:
        ShaderModule() = default;
        ShaderModule(const ShaderModule&) = delete;
        ShaderModule& operator=(const ShaderModule&) = delete;
        ~ShaderModule();

        VkShaderModule handle() const { return _module; }
        const ShaderReflection& reflection() const { return _reflection; }
        const std::filesystem::path& path() const { return _path; }

      private:
        friend class ShaderLibrary;
        Status load(VkDevice device, const VkAllocationCallbacks* allocator, const std::filesystem::path& path,
                    VkShaderStageFlagBits stage);

        VkDevice _device{};
        const VkAllocationCallbacks* _allocator{};
        VkShaderModule _module{};
        ShaderReflection _reflection;
        std::filesystem::path _path;
    };

    // A reload starts with a shallow snapshot. Unchanged modules are immutable and can be shared.
    class ShaderLibrary
    {
      public:
        explicit ShaderLibrary(const VulkanDeviceInfo& vk) : _vk(&vk) {}

        Result<const ShaderModule*> get(const std::string& name, const std::filesystem::path& path,
                                        VkShaderStageFlagBits stage);
        void invalidate(const std::set<std::string>& changed);
        void clear() { _modules.clear(); }
        size_t size() const { return _modules.size(); }

      private:
        const VulkanDeviceInfo* _vk;
        std::map<std::string, std::shared_ptr<const ShaderModule>> _modules;
    };
} // namespace Eugenix::Vulkan

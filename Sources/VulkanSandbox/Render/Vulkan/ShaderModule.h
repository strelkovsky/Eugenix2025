#pragma once
#include "Result.h"
#include <filesystem>
#include <fstream>
#include <vector>

namespace Eugenix::Vulkan
{
    class ShaderModule
    {
      public:
        ShaderModule() = default;
        ShaderModule(const ShaderModule&) = delete;
        ShaderModule& operator=(const ShaderModule&) = delete;

        ~ShaderModule()
        {
            if (_module)
                vkDestroyShaderModule(_device, _module, _allocator);
        }

        Result<> load(VkDevice device, const VkAllocationCallbacks* allocator,
                      const std::filesystem::path& path)
        {
            if (_module)
                return fail(ErrorKind::InvalidState, "Shader module already loaded");
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            if (!file)
                return fail(ErrorKind::Asset, "Missing SPIR-V: " + path.string());

            const std::streamoff bytes = file.tellg();
            if (bytes < 20 || bytes % sizeof(uint32_t))
                return fail(ErrorKind::Asset, "Invalid SPIR-V size: " + path.string());
            std::vector<uint32_t> words(size_t(bytes) / sizeof(uint32_t));
            file.seekg(0);
            if (!file.read(reinterpret_cast<char*>(words.data()), bytes) || words.front() != 0x07230203u)
                return fail(ErrorKind::Asset, "Invalid SPIR-V: " + path.string());

            VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            info.codeSize = size_t(bytes);
            info.pCode = words.data();
            VkShaderModule module{};
            EX_TRY(
                checkResult(vkCreateShaderModule(device, &info, allocator, &module), "vkCreateShaderModule"));
            _device = device;
            _allocator = allocator;
            _module = module;
            _name = path.stem().string();
            return {};
        }

        const std::string& name() const { return _name; }

        VkShaderModule Get() const
        {
            return _module;
        }

      private:
        VkDevice _device{};
        const VkAllocationCallbacks* _allocator{};
        VkShaderModule _module{};
        std::string _name;
    };
} // namespace Eugenix::Vulkan

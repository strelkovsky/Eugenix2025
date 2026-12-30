#include "DeviceInfo.h"
#include "ShaderModule.h"

#include <format>
#include <fstream>

namespace Eugenix::Vulkan
{
    ShaderModule::~ShaderModule()
    {
        if (_module)
            vkDestroyShaderModule(_device, _module, _allocator);
    }

    Status ShaderModule::load(VkDevice device, const VkAllocationCallbacks* allocator,
                              const std::filesystem::path& path, VkShaderStageFlagBits stage)
    {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file)
            return fail(ErrorKind::Asset, "Missing SPIR-V: " + path.string());
        const std::streamoff bytes = file.tellg();
        if (bytes < 20 || bytes % sizeof(uint32_t))
            return fail(ErrorKind::Asset, "Invalid SPIR-V size: " + path.string());
        std::vector<uint32_t> words(size_t(bytes) / sizeof(uint32_t));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char*>(words.data()), bytes))
            return fail(ErrorKind::Asset, "Cannot read SPIR-V: " + path.string());

        EX_ASSIGN(_reflection, reflectShader(words));
        if (_reflection.stage != stage)
            return fail(ErrorKind::Asset, std::format("SPIR-V stage mismatch, expected {:#x}, found {:#x}",
                                                      uint32_t(stage), uint32_t(_reflection.stage)));

        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = size_t(bytes);
        info.pCode = words.data();
        VkShaderModule module{};
        EX_TRY(checkResult(vkCreateShaderModule(device, &info, allocator, &module), "vkCreateShaderModule"));
        _device = device;
        _allocator = allocator;
        _module = module;
        _path = path;
        return {};
    }

    Result<const ShaderModule*> ShaderLibrary::get(const std::string& name, const std::filesystem::path& path,
                                                   VkShaderStageFlagBits stage)
    {
        if (auto it = _modules.find(name); it != _modules.end() && it->second->path() == path)
        {
            if (it->second->reflection().stage != stage)
                return fail(ErrorKind::Asset, "Cached shader stage mismatch: " + name);
            return it->second.get();
        }

        auto module = std::make_shared<ShaderModule>();
        auto status = module->load(_vk->device, _vk->allocator, path, stage);
        if (!status)
        {
            status.error().message = name + ": " + status.error().message;
            return std::unexpected(std::move(status.error()));
        }
        _modules.insert_or_assign(name, module);
        return module.get();
    }

    void ShaderLibrary::invalidate(const std::set<std::string>& changed)
    {
        for (const auto& name : changed)
            _modules.erase(name);
    }
} // namespace Eugenix::Vulkan

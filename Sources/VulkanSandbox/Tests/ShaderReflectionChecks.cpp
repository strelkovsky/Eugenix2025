#include "Render/Vulkan/PipelineCatalog.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>

using namespace Eugenix::Vulkan;
namespace fs = std::filesystem;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Shader reflection check failed at line %d: %s\n", __LINE__, #expression); \
            return 1; \
        } \
    } while (false)

int main()
{
    CHECK(!reflectShader({}));
    uint32_t invalid[] = {0, 0x10000, 0, 1, 0, 0};
    CHECK(!reflectShader(invalid));
    invalid[0] = 0x07230203;
    CHECK(!reflectShader(invalid));
    invalid[5] = 2u << 16;
    CHECK(!reflectShader(invalid));

    ShaderReflection vertex, fragment;
    std::set<std::string> active;
    for (const char* group : {"LegacyShaders", "TutorialShaders", "DebugDrawShaders", "OriginalShaders"})
    {
        std::ifstream manifest(fs::path(TUTORIAL_SPV) / (std::string(group) + ".stages"));
        CHECK(manifest);
        std::string name;
        while (std::getline(manifest, name))
            CHECK(!name.empty() && active.insert(name).second);
        CHECK(manifest.eof());
    }
    for (const auto& name : active)
    {
        const auto path = fs::path(TUTORIAL_SPV) / (name + ".spv");
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff bytes = file.tellg();
        CHECK(bytes > 0 && bytes % 4 == 0);
        std::vector<uint32_t> words(size_t(bytes) / 4);
        CHECK(file.seekg(0).read(reinterpret_cast<char*>(words.data()), bytes));
        auto shader = reflectShader(words);
        if (!shader)
            std::fprintf(stderr, "%s: %s\n", path.string().c_str(), shader.error().message.c_str());
        CHECK(shader && shader->codeBytes == size_t(bytes));
        if (path.filename() == "main_ubo.vert.spv")
            vertex = *shader;
        if (path.filename() == "lessonPresent.frag.spv")
            fragment = *shader;
    }
    CHECK(vertex.stage == VK_SHADER_STAGE_VERTEX_BIT && vertex.inputs.size() == 2);
    CHECK(vertex.simpleVertexInputs);
    CHECK(vertex.inputs[1].location == 1 && vertex.inputs[1].format == VK_FORMAT_R32G32B32_SFLOAT);
    CHECK(vertex.resources.size() == 1 && vertex.resources.front().type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER);
    Pipelines::Layout layout;
    layout.bindings.push_back({0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, VkShaderStageFlags(vertex.stage)});
    const VkVertexInputAttributeDescription inputs[] = {{0, 0, VK_FORMAT_R32G32_SFLOAT}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT}};
    CHECK(!vertex.validate(layout, nullptr, nullptr, {}));
    CHECK(vertex.validate(layout, nullptr, nullptr, inputs));

    CHECK(fragment.stage == VK_SHADER_STAGE_FRAGMENT_BIT && fragment.pushOffset == 0 && fragment.pushBytes == 112);
    CHECK(fragment.resources.size() == 1 && fragment.resources[0].binding == 5);
    CHECK(!fragment.validate(layout, nullptr, nullptr, {}));
    layout.bindings.push_back({0, 5, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VkShaderStageFlags(fragment.stage)});
    layout.push = {VkShaderStageFlags(fragment.stage), 0, 108};
    CHECK(!fragment.validate(layout, nullptr, nullptr, {}));
    layout.push.size = 112;
    CHECK(fragment.validate(layout, nullptr, nullptr, {}));
    VkDescriptorSetAndBindingMappingEXT entry{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_AND_BINDING_MAPPING_EXT};
    entry.bindingCount = 1;
    VkShaderDescriptorSetAndBindingMappingInfoEXT mapping{VK_STRUCTURE_TYPE_SHADER_DESCRIPTOR_SET_AND_BINDING_MAPPING_INFO_EXT};
    mapping.pMappings = &entry;
    mapping.mappingCount = 1;
    CHECK(!fragment.validate(layout, nullptr, &mapping, {}));
    entry.firstBinding = 5;
    CHECK(fragment.validate(layout, nullptr, &mapping, {}));

    auto& binding = layout.bindings.back();
    binding.stages = vertex.stage;
    CHECK(!fragment.validate(layout, nullptr, nullptr, {}));
    binding.stages = fragment.stage;
    binding.type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    CHECK(!fragment.validate(layout, nullptr, nullptr, {}));
    binding.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    fragment.resources.front().count = 4;
    CHECK(!fragment.validate(layout, nullptr, nullptr, {}));
    binding.count = 4;
    binding.set = fragment.resources.front().set = 1;
    Pipelines::Layout extra;
    extra.bindings.push_back(binding);
    layout.bindings.pop_back();
    CHECK(fragment.validate(layout, &extra, nullptr, {}));
    std::printf("SPIR-V reflection | %zu modules, layout validation and malformed input verified\n", active.size());
    return 0;
}

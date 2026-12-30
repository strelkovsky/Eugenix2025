#include "Render/Vulkan/Material.h"
#include "Render/Vulkan/MaterialVariants.h"
#include "Render/Vulkan/ShaderReflection.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <set>

using namespace Eugenix::Vulkan;
using namespace Eugenix::Vulkan::Materials;
namespace fs = std::filesystem;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Material check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    bool checkSurface(const Pipelines::Program& program, unsigned colors)
    {
        const auto path = fs::path(TUTORIAL_SPV) / (program.fragment + ".spv");
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        const std::streamoff bytes = file.tellg();
        CHECK(bytes > 0 && bytes % 4 == 0);
        std::vector<uint32_t> words(size_t(bytes) / 4);
        CHECK(file.seekg(0).read(reinterpret_cast<char*>(words.data()), bytes));
        const auto shader = reflectShader(words);
        CHECK(shader && shader->stage == VK_SHADER_STAGE_FRAGMENT_BIT);
        CHECK(shader->outputs.size() == colors);
        for (unsigned i = 0; i < colors; ++i)
            CHECK(shader->outputs[i].location == i);
        const bool indexed = std::ranges::any_of(shader->resources, [](const auto& resource) {
            return resource.set == 1 && resource.binding == 0 && resource.count == Table::capacity;
        });
        CHECK(indexed == program.usesTextureTable);
        CHECK(shader->pushBytes == (indexed ? 0u : sizeof(MaterialFactors)));
        return true;
    }

    bool variants()
    {
        std::ifstream manifest(fs::path(TUTORIAL_SPV) / "OriginalShaders.stages");
        std::set<std::string> active, selected;
        std::string name;
        while (std::getline(manifest, name))
            active.insert(name);
        CHECK(!active.empty());
        Pipelines::Program program;
        program.depthWrite = false;
        program.blend = Pipelines::Blend::Premultiplied;
        auto select = [&](GltfVariant variant, Binding binding) {
            CHECK(variant.apply(program, binding));
            CHECK(program.usesTextureTable == (binding == Binding::Bindless));
            CHECK(!program.depthWrite && program.blend == Pipelines::Blend::Premultiplied);
            CHECK(active.contains(program.vertex) && active.contains(program.fragment));
            return true;
        };

        for (auto binding : {Binding::Bindless, Binding::Direct})
        {
            for (auto lighting : {Lighting::Analytic, Lighting::IBL, Lighting::SSR})
            {
                for (unsigned bits = 0; bits < 16; ++bits)
                {
                    Outputs outputs{bool(bits & 1), bool(bits & 2), bool(bits & 4), bool(bits & 8)};
                    CHECK(select(GltfVariant::camera(lighting, outputs), binding));
                    CHECK(selected.insert(program.fragment).second);
                    CHECK(program.vertex.ends_with("Motion.vert") == outputs.motion);
                    CHECK(program.vertex.contains("Bindless") == program.usesTextureTable);
                    const unsigned base = lighting == Lighting::SSR ? 4 : (bits & 7) ? 2 : 1;
                    if (!checkSurface(program, base + outputs.gtao + outputs.contact + outputs.ssgi + outputs.motion))
                    {
                        std::fprintf(stderr, "Incompatible shader: %s\n", program.fragment.c_str());
                        return false;
                    }
                }
            }
            CHECK(select(GltfVariant::shadow(), binding));
            CHECK(selected.insert(program.fragment).second);
            for (bool ibl : {false, true})
            {
                CHECK(select(GltfVariant::planar(ibl), binding));
                CHECK(selected.insert(program.fragment).second);
            }
        }
        for (bool ibl : {false, true})
        {
            CHECK(select(GltfVariant::water(ibl), Binding::Direct));
            CHECK(selected.insert(program.fragment).second);
        }
        CHECK(select(GltfVariant::depth(), Binding::Bindless));
        const auto saved = program;
        CHECK(!GltfVariant::depth().apply(program, Binding::Direct));
        CHECK(!GltfVariant::water(true).apply(program, Binding::Bindless));
        CHECK(program == saved);

        for (auto path : {BistroPath::Direct, BistroPath::Bindless, BistroPath::Task})
            for (auto shading : {BistroShading::Forward, BistroShading::ForwardSSR, BistroShading::GBuffer})
            {
                const auto* fragment = bistroFragment(shading, path);
                CHECK(fragment && active.contains(fragment) && selected.insert(fragment).second);
            }
        std::printf("Materials | %zu distinct fragment variants, 96 reflected camera interfaces\n", selected.size());
        return true;
    }

    bool records()
    {
        Texture color, normal, properties, emission, depth, shadow;
        normal.format = VK_FORMAT_BC5_UNORM_BLOCK;
        SceneMaterial material{&color, &normal};
        material.foliage = true;
        const Surface fallback(material);
        CHECK(fallback.flags == glm::vec4(3, 0, 0, 0));
        CHECK(fallback.maps[2] == &normal && fallback.maps[3] == &color);

        material.properties = &properties;
        material.emission = &emission;
        material.roughnessScale = .5f;
        material.window = true;
        material.glass = true;
        CHECK(Surface(material).flags == glm::vec4(3, 2, 1, .5f));
        material.pavement = true;
        material.depthMap = &depth;
        material.reliefMetres = .02f;
        const Surface relief(material);
        CHECK(relief.flags == glm::vec4(3, -1, -.02f, .5f));
        CHECK(relief.maps[3] == &depth);

        std::array<Texture*, 6> bindings{};
        Pipelines::Program program;
        material.occlusion = &properties;
        CHECK(bindInstance(material, program, bindings, nullptr) == 0x2f);
        relief.bind(bindings, &shadow);
        CHECK(bindings[4] == &shadow && bindings[5] == &properties);
        CHECK(program.depthWrite && program.blend == Pipelines::Blend::Opaque);
        material.factors.flags.z = 1;
        CHECK(bindInstance(material, program, bindings, &color) == surfaceMask);
        CHECK(bindings[5] == &color && !program.depthWrite && program.blend == Pipelines::Blend::Premultiplied);

        Table table;
        BistroRecord first;
        CHECK(table.append(material, first));
        CHECK(table.textures().size() == 4 && first.flags == relief.flags);
        for (unsigned i = 0; i < 4; ++i)
            CHECK(table.textures()[first.maps[i]] == bindings[i]);
        material.factors.flags.w = 92;
        GltfRecord second;
        CHECK(table.append(material, second));
        CHECK(first.maps == second.maps && first.flags == second.lighting && table.textures().size() == 4);
        CHECK(second.factors.flags.w == first.maps.z && material.factors.flags.w == 92);
        material.occlusion = nullptr;
        CHECK(!table.append(material, second));

        std::vector<Texture> textures(Table::capacity);
        for (unsigned i = 0; i < Table::capacity - 4; ++i)
        {
            material.albedo = &textures[i];
            CHECK(table.append(material, first));
        }
        CHECK(table.textures().size() == Table::capacity);
        material.occlusion = &textures.back();
        CHECK(!table.append(material, second) && table.textures().size() == Table::capacity);
        material.albedo = &color;
        CHECK(table.append(material, first));
        return true;
    }
}

int main()
{
    return records() && variants() ? 0 : 1;
}

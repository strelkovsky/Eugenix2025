#pragma once

#include "Pipeline.h"
#include "Texture.h"
#include <glm/glm.hpp>

namespace Eugenix::Vulkan
{
    // Bit layout shared with BistroGltf.glsl. These are per-material data,
    // independent of the attachments and shader stages chosen for a pass.
    struct alignas(16) MaterialFactors
    {
        enum Feature : uint32_t
        {
            NormalMap = 1u,
            Relief = 2u,
            LeafThickness = 4u,
            Terrain = 8u,
            Splat = 16u,
            Streaming = 32u,
            BiomeFoliage = 64u,
            Water = 128u
        };

        glm::vec4 baseColor{1.f};
        glm::vec4 emissionCutoff{}; // Linear emissive RGB, alpha cutoff (-1 for opaque).
        glm::vec4 surface{1.f}; // Roughness, metallic, normal scale, AO strength.
        glm::uvec4 flags{0u}; // Double sided, features, alpha blend, material ID or bindless AO index.

        bool has(Feature feature) const { return (flags.y & feature) != 0; }
    };
    static_assert(sizeof(MaterialFactors) == 64 && offsetof(MaterialFactors, flags) == 48);

    // Non-owning. The scene keeps all textures alive for the lifetime of the table.
    struct SceneMaterial
    {
        Texture *albedo{}, *normal{}, *properties{}, *emission{};
        bool foliage{}, glass{}, doubleSided{};
        float roughnessScale = 1.f;
        bool window{}, pavement{};
        Texture* depthMap{};
        float reliefMetres{};
        bool opaqueAlbedo{};
        Texture* occlusion{};
        MaterialFactors factors;

        bool transparent() const { return factors.flags.z != 0; }
    };

    namespace Materials
    {
        // The first four bindings are identical for direct and indexed draws.
        struct Surface
        {
            std::array<Texture*, 4> maps;
            glm::vec4 flags;

            explicit Surface(const SceneMaterial& material);
            void bind(std::array<Texture*, 6>& textures, Texture* shadow) const;
        };

        constexpr uint32_t surfaceMask = 0xf;
        // The sixth slot is either material AO or a planar reflection without material LOD bias.
        uint32_t bindInstance(const SceneMaterial& material, Pipelines::Program& program,
                              std::array<Texture*, 6>& textures, Texture* planar);

        struct alignas(16) BistroRecord
        {
            glm::uvec4 maps;
            glm::vec4 flags;
        };
        struct alignas(16) GltfRecord
        {
            MaterialFactors factors;
            glm::uvec4 maps;
            glm::vec4 lighting;
        };
        static_assert(sizeof(BistroRecord) == 32 && offsetof(BistroRecord, flags) == 16);
        static_assert(sizeof(GltfRecord) == 96 && offsetof(GltfRecord, maps) == 64 &&
                      offsetof(GltfRecord, lighting) == 80);

        // A failed append leaves the caller free to fall back to ordinary descriptor sets.
        class Table
        {
          public:
            static constexpr uint32_t capacity = 512;
            const std::vector<Texture*>& textures() const { return _textures; }
            [[nodiscard]] bool append(const SceneMaterial& material, BistroRecord& record);
            [[nodiscard]] bool append(const SceneMaterial& material, GltfRecord& record);

          private:
            uint32_t index(Texture* texture);
            std::vector<Texture*> _textures;
        };
    }
} // namespace Eugenix::Vulkan

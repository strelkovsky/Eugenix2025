#include "Material.h"

#include <algorithm>

namespace Eugenix::Vulkan::Materials
{
    Surface::Surface(const SceneMaterial& m)
        : maps{m.albedo, m.normal, m.properties ? m.properties : m.normal,
               m.depthMap ? m.depthMap : m.emission ? m.emission : m.albedo}
    {
        const bool bc5 = m.normal && m.normal->format == VK_FORMAT_BC5_UNORM_BLOCK;
        // The fourth slot holds either emission (+1) or relief depth (-metres).
        const float detail = m.depthMap ? -m.reliefMetres : float(m.emission != nullptr);
        const float surface = m.pavement ? -1.f : m.window ? 2.f : float(m.glass);
        flags = {float(m.foliage) + (bc5 ? 2.f : 0.f), surface, detail, m.properties ? m.roughnessScale : 0.f};
    }

    void Surface::bind(std::array<Texture*, 6>& textures, Texture* shadow) const
    {
        std::ranges::copy(maps, textures.begin());
        textures[4] = shadow;
    }

    uint32_t bindInstance(const SceneMaterial& material, Pipelines::Program& program,
                          std::array<Texture*, 6>& textures, Texture* planar)
    {
        program.blend = material.transparent() ? Pipelines::Blend::Premultiplied : Pipelines::Blend::Opaque;
        program.depthWrite = !material.transparent();
        textures[5] = planar ? planar : material.occlusion;
        return planar ? surfaceMask : surfaceMask | (1u << 5);
    }

    uint32_t Table::index(Texture* texture)
    {
        // Identity includes the loader's encoding and addressing choices.
        const auto it = std::ranges::find(_textures, texture);
        const auto id = uint32_t(it - _textures.begin());
        if (it == _textures.end())
            _textures.push_back(texture);
        return id;
    }

    bool Table::append(const SceneMaterial& material, BistroRecord& record)
    {
        if (!material.albedo || !material.normal)
            return false;
        const Surface surface(material);
        const auto start = _textures.size();
        glm::uvec4 maps;
        for (uint32_t slot = 0; slot < surface.maps.size(); ++slot)
            maps[slot] = index(surface.maps[slot]);
        if (_textures.size() > capacity)
        {
            _textures.resize(start);
            return false;
        }
        record = {maps, surface.flags};
        return true;
    }

    bool Table::append(const SceneMaterial& material, GltfRecord& record)
    {
        if (!material.properties || !material.emission || !material.occlusion)
            return false;
        const auto start = _textures.size();
        auto factors = material.factors;
        factors.flags.w = index(material.occlusion);
        BistroRecord surface;
        if (!append(material, surface))
        {
            _textures.resize(start);
            return false;
        }
        record = {factors, surface.maps, surface.flags};
        return true;
    }
} // namespace Eugenix::Vulkan::Materials

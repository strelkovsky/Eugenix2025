#pragma once

#include "Tutorials/GltfScene.h"
#include "SandboxCommon/Games/Game.h"
#include <cstring>

namespace Eugenix::Vulkan::Tutorial::GameScene
{
    namespace Range = Sandbox::Range;

    enum MeshId : uint32_t { Block, Plate, RoundMark };
    enum Finish : uint32_t
    {
        Steel, Enamel, Graphite, Deck, BackWall, Warning, Skylight, CoolStrip, WarmStrip,
        OrangeStrip, GreenStrip, Armed, Scored, Scorch, Ember, Spark, FinishCount
    };

    // The front plane matches the ray test in Game.h. Keep the bevel inside the
    // silhouette and use a solid rim so the shadow pass sees a disc, not a quad.
    inline Geometry::MeshData plate()
    {
        Geometry::MeshData mesh;
        constexpr uint32_t segments = 64;
        mesh.vertices.push_back({{0,0,.5f}, {0,0,1}, {.5f,.5f}});
        mesh.vertices.push_back({{0,0,-.5f}, {0,0,-1}, {.5f,0}});
        for (uint32_t i = 0; i < segments; ++i)
        {
            const float a = two_pi<float>() * i / segments;
            const vec2 dir{std::cos(a), std::sin(a)};
            const vec2 rimUV{.5f,0};
            const vec3 front{dir * .49f,.5f}, edge{dir * .5f,.22f}, rear{dir * .5f,-.5f};
            const vec3 bevel{dir * .707107f,.707107f};
            mesh.vertices.push_back({front, {0,0,1}, .5f + dir * .49f});
            mesh.vertices.push_back({front, bevel, rimUV});
            mesh.vertices.push_back({edge, bevel, rimUV});
            mesh.vertices.push_back({edge, vec3(dir,0), rimUV});
            mesh.vertices.push_back({rear, vec3(dir,0), rimUV});
            mesh.vertices.push_back({rear, {0,0,-1}, rimUV});
            const uint32_t k = 2 + i * 6, j = 2 + ((i + 1) % segments) * 6;
            mesh.indices.insert(mesh.indices.end(), {0,k,j, 1,j+5,k+5,
                k+1,k+2,j+1, j+1,k+2,j+2, k+3,k+4,j+3, j+3,k+4,j+4});
        }
        return mesh;
    }

    using Pixel = std::array<uint8_t, 4>;
    // Create source maps only at upload time. uploadGltf generates mipmaps and
    // chooses sRGB for paint/emission and linear storage for surface properties.
    template<class Sample>
    Assets::Gltf::Map map(Assets::Gltf::Scene& source, int w, int h, Sample sample)
    {
        auto& image = source.images.emplace_back();
        image.width = w;
        image.height = h;
        image.channels = 4;
        image.pixels = {new uint8_t[image.size()], [](void* p) { delete[] static_cast<uint8_t*>(p); }};
        auto* out = image.pixels.get();
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const Pixel pixel = sample((x + .5f) / w, (y + .5f) / h);
                std::memcpy(out, pixel.data(), 4);
                out += 4;
            }
        return {source.images.size() - 1, false};
    }

    inline bool digit(float x, float y, int n)
    {
        constexpr unsigned mask[] = {63,6,91,79,102,109};
        const auto bits = mask[n];
        if (std::abs(x) < .44f)
            return (bits & 1 && std::abs(y-1) < .08f) || (bits & 8 && std::abs(y+1) < .08f) ||
                   (bits & 64 && std::abs(y) < .08f);
        const auto bit = x > 0 ? (y > 0 ? 2 : 4) : (y > 0 ? 32 : 16);
        return (bits & bit) && std::abs(std::abs(x)-.5f) < .08f && std::abs(std::abs(y)-.5f) < .44f;
    }

    inline Pixel targetMask(float u, float v, bool scored)
    {
        const float x = 2*u-1, y = 2*v-1, r = std::sqrt(x*x+y*y);
        bool symbol = r < .26f;
        if (scored)
        {
            const float stroke = x < -.09f ? -.88f*(x+.34f) : 1.067f*(x+.09f)-.22f;
            symbol = x > -.34f && x < .36f && std::abs(y-stroke) < .072f;
        }
        const bool ring = std::abs(r-.87f) < .052f || std::abs(r-.70f) < .014f ||
                          std::abs(r-.47f) < .012f;
        const bool ticks = r > .53f && r < .79f && std::min(std::abs(x),std::abs(y)) < .018f;
        const uint8_t intensity = symbol || ring || ticks ? 255 : 0;
        return {intensity,intensity,intensity,255};
    }

    inline void palette(Assets::Gltf::Scene& source)
    {
        source.materials.resize(FinishCount);
        const auto finish = [&](Finish id, vec3 linear, float roughness, float metallic, vec3 glow = {})
            -> Assets::Gltf::Material&
        {
            auto& m = source.materials[id];
            m.color = vec4(linear,1);
            m.roughness = roughness;
            m.metallic = metallic;
            m.emissive = glow;
            return m;
        };
        finish(Steel, {.24f,.32f,.39f}, .31f, .84f);
        finish(Enamel, {.48f,.57f,.61f}, .42f, .06f);
        finish(Graphite, {.047f,.066f,.094f}, .43f, .46f);
        finish(Skylight, {.055f,.08f,.1f}, .68f, .12f, {.008f,.019f,.031f});
        finish(CoolStrip, {.1f,.32f,.4f}, .28f, .08f, {.28f,2.4f,3.8f});
        finish(WarmStrip, vec3(.6f), .22f, 0, {5.f,4.1f,2.9f});
        finish(OrangeStrip, {.55f,.13f,.02f}, .25f, .1f, {2.8f,.24f,.016f});
        finish(GreenStrip, {.02f,.42f,.28f}, .25f, .1f, {.01f,2.3f,.98f});
        for (auto id : {Armed, Scored})
        {
            auto& m = finish(id, {.026f,.036f,.052f}, .52f, .68f,
                             source.materials[id == Armed ? OrangeStrip : GreenStrip].emissive);
            m.emission = map(source, 256, 256, [id](float u, float v) { return targetMask(u,v,id == Scored); });
        }
        // Thin impact effects receive light but should not enter the caster list.
        finish(Scorch, vec3(.007f), .92f, 0).blend = true;
        finish(Ember, {.16f,.03f,.006f}, .7f, 0, {1.8f,.15f,.01f}).blend = true;
        finish(Spark, vec3(.1f), .6f, 0, {8.f,2.5f,.12f}).blend = true;

        auto& wall = finish(BackWall, vec3(1), .57f, .22f);
        wall.baseColor = map(source, 1024, 448, [](float u, float v) -> Pixel
        {
            const float x = (u-.5f)*16, y = v*7;
            const int lane = std::clamp(int(x/2.65f + 2.5f),0,4);
            const float dx = x - (lane-2)*2.65f, dy = y-5.04f;
            if (digit(2.2f*dx+.72f,2.2f*dy,0) || digit(2.2f*dx-.72f,2.2f*dy,lane+1))
                return {210,221,222,255};
            if (std::abs(y-4.25f)<.018f || std::abs(y-1.6f)<.018f) return {38,49,60,255};
            return {94,115,130,255};
        });
        auto& tape = finish(Warning, vec3(1), .6f, .04f);
        tape.baseColor = map(source, 512, 8, [](float u,float v) -> Pixel
        {
            return int(u*64 + (1-v)*.58f)%2 ? Pixel{246,150,30,255} : Pixel{31,35,42,255};
        });

        // On the top face of CreateBox, U follows Z and V follows X.
        auto& deck = finish(Deck, vec3(1), 1, 1);
        deck.baseColor = map(source, 1024, 1024, [](float u,float v) -> Pixel
        {
            const float z = (u-.5f)*20, x = (v-.5f)*16;
            const float lane = std::abs(std::remainder(x,2.65f));
            if (std::abs(z-1)<.1f)
                return int((x-z+12)*4)%2 ? Pixel{245,148,34,255} : Pixel{29,33,42,255};
            if (z<1 && std::abs(x)<6.6f && (std::abs(lane-1.08f)<.023f ||
                (lane<.028f && std::abs(std::remainder(z,1.f))<.17f)))
                return {141,177,181,255};
            const float seam = std::max(std::abs(std::remainder(x,2.f)),std::abs(std::remainder(z,2.f)));
            if (seam>.982f) return {28,34,40,255};
            return {79,97,108,255};
        });
        deck.metallicRoughness = map(source, 256, 256, [](float u,float v) -> Pixel
        {
            const int tile = int(u*10) + int(v*8);
            return {255,uint8_t(tile%2 ? 110 : 122),86,255};
        });
    }

    inline Finish material(const Range::Box& b)
    {
        switch (b.material())
        {
        case Range::Floor: return Deck;
        case Range::Ceiling: return Skylight;
        case Range::Light:
            if (b.tint.y < .5f) return OrangeStrip;
            if (b.tint.x < .25f) return GreenStrip;
            return b.tint.x > .8f ? WarmStrip : CoolStrip;
        case Range::Hazard: return Warning;
        case Range::Target: return Armed;
        case Range::Cleared: return Scored;
        case Range::Mark: return b.extent.w < .18f ? Ember : Scorch;
        case Range::Spark: return Spark;
        default:
            if (b.center.z < -10.f) return BackWall;
            if (b.tint.x > .5f) return Enamel;
            return b.tint.x < .1f ? Graphite : Steel;
        }
    }
} // namespace Eugenix::Vulkan::Tutorial::GameScene

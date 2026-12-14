#include "SandboxCommon/Imaging/Environment.h"
#include "SandboxCommon/Imaging/Patterns.h"
#include "SandboxCommon/Imaging/SSAO.h"
#include <cstdio>

namespace
{
    using namespace Eugenix;
    using namespace Eugenix::Sandbox;

    int failures{};

    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    void checkImages()
    {
        auto checker = Patterns::DeferredChecker();
        check(checker.Valid() && checker.width == 64 && checker.channels == 4 &&
                  checker.pixels[7 * 4] == 105 && checker.pixels[8 * 4] == 215 &&
                  checker.pixels[(8 * 64 + 8) * 4] == 105 && checker.pixels[3] == 255,
              "Deferred checker");
        checker.pixels.pop_back();
        check(!checker.Valid(), "Truncated texture");

        const auto terrain = Patterns::TerrainHeight();
        check(terrain.Valid() && terrain.channels == 1 && terrain.pixels.size() == 128 * 128 &&
                  terrain.pixels[57 * 128 + 43] > 160,
              "R8 height map");
        const auto sprite = Patterns::BreakoutSprite();
        check(sprite.Valid() && sprite.pixels[0] == 190 && sprite.pixels[9 * 4] == 255, "Sprite border");
        for (int i = 0; i < Patterns::BindlessCount; ++i)
            check(Patterns::BindlessTile(i).Valid(), "Bindless tile");

        const auto flat = Imaging::CreateNormalMap<1>([](float, float) { return 1.0f; },
                                                      [](float, float) { return uint8_t{42}; });
        check(flat.pixels == std::vector<uint8_t>{128, 128, 255, 42}, "Flat normal and custom alpha");
        const auto normal = Patterns::SurfaceNormals(Patterns::NormalAlpha::Opaque);
        const auto depth = Patterns::SurfaceNormals(Patterns::NormalAlpha::Depth);
        bool sameRgb = normal.Valid() && depth.Valid() && normal.pixels.size() == depth.pixels.size();
        bool hasDepth = false;
        for (std::size_t p = 0; sameRgb && p < normal.pixels.size(); p += 4)
        {
            sameRgb =
                std::equal(normal.pixels.data() + p, normal.pixels.data() + p + 3, depth.pixels.data() + p) &&
                normal.pixels[p + 3] == 255;
            hasDepth |= depth.pixels[p + 3] != 255;
        }
        check(sameRgb && hasDepth, "Normal and parallax maps");
    }

    void checkEnvironment()
    {
        const auto cube = Environment::ColorCube();
        constexpr int red[] = {235, 60, 100, 120, 230, 110};
        check(cube.Valid() && cube.layers == 6 && cube.width == 64, "Cubemap dimensions");
        for (int face = 0; face < 6; ++face)
            check(cube.pixels[(face * 64 * 64 + 8) * 4] == red[face], "Cubemap face order");

        const auto sky = Environment::SkyCube(Environment::SkyPanorama());
        constexpr int center = (128 * 256 + 128) * 4;
        constexpr int stride = 256 * 256 * 4;
        check(sky.Valid() && sky.layers == 6 && sky.width == 256 &&
                  sky.pixels[2 * stride + center + 2] > sky.pixels[3 * stride + center + 2],
              "Sky +Y and -Y");
        check(!Environment::SkyCube({}).Valid(), "Reject empty panorama");
    }

    template <std::size_t Count>
    void checkKernel(const Sampling::SSAOKernel<Count>& kernel, std::mt19937& random)
    {
        static_assert(sizeof(kernel) == Count * 16);
        std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        for (std::size_t i = 0; i < Count; ++i)
        {
            const float z = unit(random);
            const float y = unit(random) * 2 - 1;
            const float x = unit(random) * 2 - 1;
            const float t = float(i) / float(Count - 1);
            const float radius = unit(random) * (0.1f + 0.9f * t * t);
            const auto expected = glm::normalize(glm::vec3(x, y, z)) * radius;
            check(kernel[i].w == 0 && glm::length(glm::vec3(kernel[i]) - expected) < 1.e-6f,
                  "SSAO hemisphere and radial distribution");
        }
    }

    void checkSSAO()
    {
        std::mt19937 random(45);
        checkKernel<32>(SSAO::CreateKernel(), random);
        random.seed(62);
        const auto samples = SSAO::CreateKernelAndNoise();
        checkKernel<64>(samples.kernel, random);
        const auto& noise = samples.noise;
        check(noise.Valid() && noise.width == 4 && noise.height == 4 && noise.channels == 4,
              "SSAO rotation texture");
        std::uniform_real_distribution<float> unit(0.0f, 1.0f);
        for (std::size_t p = 0; p < noise.pixels.size(); p += 4)
        {
            const float angle = unit(random) * glm::two_pi<float>();
            const auto rotation = glm::vec2(noise.pixels[p], noise.pixels[p + 1]) / 127.5f - 1.0f;
            check(glm::length(rotation - glm::vec2(std::cos(angle), std::sin(angle))) < 0.012f &&
                      noise.pixels[p + 2] == 0 && noise.pixels[p + 3] == 255,
                  "SSAO noise after kernel");
        }
    }
} // namespace

int main()
{
    checkImages();
    checkEnvironment();
    checkSSAO();
    return failures == 0 ? 0 : 1;
}

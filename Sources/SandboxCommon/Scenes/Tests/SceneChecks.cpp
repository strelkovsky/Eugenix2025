#include "SandboxCommon/Scenes/Deferred.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/Scenes/Rooms.h"
#include "SandboxCommon/Scenes/Shadows.h"

#include <cmath>
#include <cstdio>

namespace
{
    using namespace Eugenix::Sandbox::Scenes;

    int failures{};

    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    bool near(float a, float b)
    {
        return std::abs(a - b) < 1e-5f;
    }

    void checkDeferred()
    {
        const auto basic = DeferredScene(1.0f, -0.7f);
        const auto stencil = DeferredScene(1.0f, -1.0f);
        check(basic.size() == 4 && basic[1].model == stencil[1].model, "Deferred layout");
        check(near(basic[2].model[0].z, 0.65f * std::sin(0.7f)) &&
                  near(stencil[2].model[0].z, 0.65f * std::sin(1.0f)),
              "Orange cube rotation");
        check(near(basic[3].model[0].x, 0.55f * std::cos(0.5f)), "Purple cube rotation");

        const auto lights = DeferredLights(0.5f);
        check(near(lights[1].position.x, 2.1f + 0.4f * std::sin(2.5f)), "Light animation phase");
        for (const auto& light : lights)
        {
            const float radius = light.volume[0].x;
            const float attenuation = 1.0f + 0.35f * radius + 0.44f * radius * radius;
            check(glm::vec3(light.volume[3]) == light.position, "Light volume origin");
            check(radius > 0.0f && near(light.intensity / attenuation, 0.06f), "Light volume threshold");
        }
    }

    void checkRooms()
    {
        const auto& hdr = HDRRoom();
        const auto& bloom = BloomRoom();
        check(hdr.size() == 8 && hdr[0].color == glm::vec3(0.65f) && bloom[0].color == glm::vec3(0.35f),
              "HDR and bloom floors");
        for (size_t i = 0; i < hdr.size(); ++i)
        {
            const auto surface = i < 5 ? Surface::Lit : Surface::Emissive;
            check(hdr[i].surface == surface && bloom[i].surface == surface, "Lamp order");
            check(hdr[i].model[3] == bloom[i].model[3], "Room object positions");
            if (i >= 5)
                check(near(hdr[i].model[0].x, 0.12f) && near(bloom[i].model[0].x, 0.22f), "Lamp sizes");
        }
        const auto still = SSAORoom(0.0f);
        const auto moved = SSAORoom(1.0f);
        check(still.size() == 6 && near(moved[3].model[0].x, 0.7f * std::cos(0.4f)), "SSAO rotation");
        for (size_t i = 0; i < still.size(); ++i)
            check((still[i].model != moved[i].model) == (i == 3), "Only one object rotates in SSAO");
    }

    void checkShadows()
    {
        const auto scene = ShadowMapping(0.3f);
        check(scene.floor.size() == 1 && scene.cubes.size() == 3 && near(scene.floor[0].model[3].y, -1.1f),
              "Floor has its own culling group");
        const glm::vec3 position(1, 2, 3);
        const auto marker = PointShadowMarker(position);
        check(PointShadowRoom().size() == 5 && marker[0].surface == Surface::Emissive &&
                  glm::vec3(marker[0].model[3]) == position,
              "Point light marker is separate from casters");
        check(PCFScene(1.0f).size() == 4 && DirectionalShadowScene(1.0f).size() == 5 &&
                  ProjectorScene().size() == 4,
              "Shadow scene sizes");
        const auto cascades = CascadedShadowScene(0.0f);
        for (size_t i = 2; i < cascades.size(); ++i)
            check(cascades[i - 1].model[3].z > cascades[i].model[3].z, "Cascade depth order");
    }

    void checkLighting()
    {
        check(GridLandmarks(0.0f)[1].model[3].y == 0.0f && GridLandmarks(0.5f)[1].model[3].y == 0.5f,
              "Grid landmark height");
        const auto aa = AntiAliasing(0.4f, true);
        check(aa[0].surface == Surface::Checker && AntiAliasing(0.4f, false)[0].surface == Surface::Lit,
              "Checker toggle");
        check(near(aa[1].model[0].y, 0.08f * std::sin(0.22f)) && near(aa[1].model[3].x, -2.0f),
              "Scale before roll and yaw, translation last");
        const glm::vec3 origin(1, 2, 3);
        check(AdvancedLighting(origin)[0].model == GammaCorrection()[0].model &&
                  GammaCorrection().size() == 5,
              "Lighting floor and gamma markers");
        check(PBRLightPosition(origin, false, 1.0f) == origin &&
                  near(PBRLightPosition(origin, true, 1.0f).x, 1.0f + 3.0f * std::sin(0.7f)),
              "PBR light motion");
        const auto& grid = PBRGrid();
        check(grid.size() == 49 && glm::vec3(grid[24].model[3]) == glm::vec3(0), "Centered PBR grid");
        for (size_t i = 0; i < grid.size(); ++i)
        {
            check(near(grid[i].metallic, float(i / 7) / 6.0f), "PBR metallic rows");
            check(near(grid[i].roughness, std::max(float(i % 7) / 6.0f, 0.05f)), "PBR roughness columns");
        }
    }
} // namespace

int main()
{
    checkDeferred();
    checkRooms();
    checkShadows();
    checkLighting();
    return failures == 0 ? 0 : 1;
}

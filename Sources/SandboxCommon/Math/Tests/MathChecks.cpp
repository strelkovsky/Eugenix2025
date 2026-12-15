#include "Engine/Math/Cubemap.h"
#include "SandboxCommon/Math/Heightmap.h"
#include "SandboxCommon/Math/Panorama.h"
#include "SandboxCommon/Math/ShadowCascades.h"
#include <cstdio>
#include <limits>

namespace
{
    using namespace Eugenix;
    using glm::vec3;
    using glm::vec4;
    int failures{};

    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    bool near(vec3 a, vec3 b)
    {
        return glm::length(a - b) < 1.e-4f;
    }

    vec3 project(const glm::mat4& matrix, vec3 point)
    {
        const vec4 clip = matrix * vec4(point, 1);
        return vec3(clip) / clip.w;
    }

    void checkCubemap()
    {
        using namespace Math::Cubemap;
        const vec3 eye(2, 1, -3);
        const auto vp = ViewProjectionsNO(eye, 1, 10);
        const vec3 axes[] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        const float s = .25f, t = -.75f;
        const vec3 rays[] = {{1, -t, -s}, {-1, -t, s}, {s, 1, t}, {s, -1, -t}, {s, -t, 1}, {-s, -t, -1}};
        for (size_t face = 0; face < vp.size(); ++face)
        {
            check(near(TexelDirection(face, 1, 1, 3), axes[face]), "Cubemap layer order");
            check(near(TexelDirection(face, 2, 0, 4), glm::normalize(rays[face])),
                  "Cubemap texel orientation");
            check(near(project(vp[face], eye + rays[face]), {s, t, -1}), "Point shadow near plane and UV");
            check(near(project(vp[face], eye + 10.f * axes[face]), {0, 0, 1}), "Point shadow far plane");
        }

        using namespace Sandbox::Panorama;
        const vec3 direction = glm::normalize(vec3(-2, .5f, -1));
        const auto angles = LongitudeLatitude(direction);
        check(near(Direction(angles.x, angles.y), direction), "Spherical coordinates");
        const uint8_t rgba[] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
        check(near(Sample(rgba, 2, 2, {-1, 0, 0}), vec3(.5f)), "Panorama seam wraps horizontally");
        check(near(Sample(rgba, 2, 2, {0, 1, 0}), {.5f, .5f, 1}), "Panorama pole clamps vertically");
    }

    void checkFrustum()
    {
        using namespace Math::Frustum;
        for (float nearClip : {NearNO, NearZO})
        {
            auto projection = Math::PerspectiveNO(glm::radians(90.f), 1, 1, 9);
            if (nearClip == NearZO)
            {
                projection[2][2] = -9.f / 8;
                projection[3][2] = -9.f / 8;
            }
            const auto planes = ExtractPlanes(projection, nearClip);
            check(SphereVisible(planes, {0, 0, -2}, 0), "Inside frustum");
            check(SphereVisible(planes, {0, 0, -.5f}, .5f), "Tangent to near plane");
            check(!SphereVisible(planes, {0, 0, -.5f}, .49f), "Before near plane");
            check(!SphereVisible(planes, {0, 0, -10}, .5f), "Beyond far plane");
            check(!SphereVisible(planes, {3, 0, -2}, .6f), "Outside side plane");
            check(SphereVisible(planes, {3, 0, -2}, .8f), "Intersects side plane");

            const Math::BoundingBox box{{}, vec3(.5f)};
            const Math::BoundingSphere sphere{{}, .5f};
            const auto tangent = glm::translate(glm::mat4(1), vec3(0, 0, -.5f));
            check(Visible(planes, tangent, box) && Visible(planes, tangent, sphere),
                  "Keep bounds touching the near plane");
            const auto behind = glm::translate(glm::mat4(1), vec3(0, 0, 2));
            check(!Visible(planes, behind, box) && !Visible(planes, behind, sphere),
                  "Reject local bounds behind camera");

            const auto corners = WorldCorners(projection, nearClip);
            check(corners && near(corners->front(), {-1, -1, -1}) && near(corners->back(), {9, 9, -9}),
                  "World corners and clip depth");
        }

        const auto planes = ExtractPlanes(glm::mat4(1), NearNO);
        const Math::BoundingBox thin{{0, 1, 0}, {.1f, 1, .1f}};
        const auto displaced = glm::translate(glm::mat4(1), vec3(4, 0, 0));
        const auto rotated = glm::rotate(displaced, glm::radians(90.f), vec3(0, 0, 1));
        const auto model = glm::scale(rotated, vec3(-1, 2, .5f));
        check(!Visible(planes, displaced, thin) && Visible(planes, model, thin),
              "Rotated non-uniform box with offset center");
        glm::mat4 shear = glm::translate(glm::mat4(1), vec3(2.3f, 0, 0));
        shear[1].x = 1;
        check(Visible(planes, shear, Math::BoundingSphere{{}, 1.f}) &&
                  !Visible(planes, shear, Math::BoundingSphere{{}, .8f}),
              "Projected sphere radius under shear");

        glm::mat4 invalid(1);
        invalid[0][0] = std::numeric_limits<float>::quiet_NaN();
        check(!WorldCorners(glm::mat4(0), NearNO) && !WorldCorners(invalid, NearZO),
              "Invalid view projection");
    }

    void checkCascades()
    {
        const auto view = glm::lookAtRH(vec3(0, 4, 8), vec3(0), vec3(0, 1, 0));
        const auto light = glm::lookAtRH(vec3(-30, 70, 40), vec3(0), vec3(0, 1, 0));
        const float fov = glm::radians(45.f);
        const std::array<float, 4> splits = {.1f, 10, 24, 55};
        const auto shadows = Sandbox::FitShadowCascades(view, light, fov, 1.5f, splits);
        check(!Sandbox::FitShadowCascades(view, light, fov, 1.5f, {.1f, 10, 10, 55}), "Empty cascade");
        check(shadows.has_value(), "Valid shadow cascades");
        if (!shadows)
            return;

        for (size_t i = 0; i < 3; ++i)
        {
            const auto p = Math::PerspectiveNO(fov, 1.5f, splits[i], splits[i + 1]);
            const auto corners = Math::Frustum::WorldCorners(p * view, Math::Frustum::NearNO);
            check(corners.has_value(), "Valid split corners");
            if (!corners)
                return;
            for (const auto& point : *corners)
                for (auto index : {i, size_t(3)})
                    check(glm::all(glm::lessThanEqual(glm::abs(project((*shadows)[index], point)), vec3(1))),
                          "Split fits both its cascade and the full shadow map");
        }
    }

    void checkGeometry()
    {
        const vec3 normal(0, 0, 1);
        const auto t = Geometry::CalculateTangentBasis(normal, {2, 0, 5}, {0, -1, 0});
        check(near(vec3(t), {1, 0, 0}) && t.w == -1, "Mirrored tangent basis");
        const auto fallback = Geometry::CalculateTangentBasis(normal, normal, {0, 1, 0});
        check(near(vec3(fallback), {1, 0, 0}), "Collapsed tangent basis");

        using namespace Sandbox::Heightmap;
        const auto mesh = CreateTerrain();
        check(mesh && mesh->vertices.size() == 97 * 97 && mesh->indices.size() == 96 * 96 * 6,
              "Heightmap grid dimensions");
        if (!mesh)
            return;
        const auto& center = mesh->vertices[48 * GridSize + 48];
        check(near(center.position, {0, 2.4f, 0}) && center.normal.y > 0 && center.tangent.w == -1,
              "Heightmap center and orientation");
        const uint32_t firstCell[] = {0, 97, 1, 1, 97, 98};
        check(std::equal(std::begin(firstCell), std::end(firstCell), mesh->indices.begin()),
              "Heightmap triangle diagonal");
    }
} // namespace

int main()
{
    checkCubemap();
    checkFrustum();
    checkCascades();
    checkGeometry();
    return failures ? 1 : 0;
}

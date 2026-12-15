#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include "Render/Debug/DebugDraw.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cstdio>

int main()
{
    using namespace Eugenix::Vulkan;
    using glm::mat4;
    using glm::vec3;
    using Depth = DebugDraw::Depth;
    int failures = 0;
    auto check = [&](bool ok, const char* message)
    {
        if (!ok)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    };
    DebugDraw lines;
    const vec3 zero(0), up(0, 1, 0);
    lines.Grid(2, 1);
    lines.SetDepth(Depth::Overlay);
    lines.Axes(mat4(1));
    check(lines.Vertices(Depth::Tested).size() == 12 && lines.Vertices(Depth::Overlay).size() == 30,
          "Grid and axes must be in separate depth batches");
    lines.Clear();
    lines.AABB(vec3(-1), vec3(1), Color::Green);
    lines.OBB(glm::translate(mat4(1), vec3(3, 0, 0)), vec3(1), Color::Cyan);
    check(lines.LineCount() == 24 && lines.Vertices(Depth::Overlay).empty(),
          "Clear must restore tested mode");
    check(lines.Vertices(Depth::Tested)[24].position.x == 2, "Box transform must preserve translation");
    lines.Clear();
    const auto model = glm::scale(glm::translate(mat4(1), vec3(3, 0, 0)), vec3(-2, 1, .5f));
    lines.Bounds(model, Eugenix::Math::BoundingBox{{1, 0, 0}, vec3(.5f)}, Color::Green);
    check(lines.LineCount() == 12 && lines.Vertices(Depth::Tested).front().position == vec3(2, -.5f, -.25f),
          "Transform the center and half axes of a local box");
    lines.Clear();
    lines.Bounds(model, Eugenix::Math::BoundingSphere{{1, 0, 0}, .5f}, Color::Red);
    bool ellipsoid = lines.LineCount() > 0;
    for (const auto& vertex : lines.Vertices(Depth::Tested))
    {
        const auto local = (vertex.position - vec3(1, 0, 0)) / vec3(-2, 1, .5f);
        ellipsoid &= std::abs(glm::length(local) - .5f) < 1.e-5f;
    }
    check(ellipsoid, "Apply non-uniform scale to all three circles");
    lines.Clear();
    lines.Circle(zero, zero, 1, Color::White);
    lines.Arrow(up, up, Color::Blue);
    lines.Capsule(zero, up, -1, Color::Green);
    check(!lines.Frustum(mat4(0)) && !lines.LineCount(), "Invalid inputs must not emit partial shapes");

    lines.Capsule(zero, up * 2.f, .5f, Color::Blue);
    bool bounds = lines.LineCount() > 0;
    for (const auto& vertex : lines.Vertices(Depth::Tested))
    {
        const vec3 p = vertex.position;
        const vec3 spine(0, glm::clamp(p.y, 0.f, 2.f), 0);
        bounds &= std::abs(glm::length(p - spine) - .5f) < 1.e-5f;
    }
    check(bounds, "Capsule radius must be measured from its central segment");
    lines.Clear();
    lines.Capsule(up, up, .5f, Color::Red);
    const auto count = lines.LineCount();
    lines.Clear();
    lines.Sphere(up, .5f, Color::Red);
    check(count && count == lines.LineCount(), "Zero-length capsule must become a sphere");

    lines.Clear();
    const auto vp =
        glm::perspectiveRH(glm::radians(65.f), 1.6f, .2f, 15.f) * glm::lookAtRH(vec3(1, 2, 3), zero, up);
    check(lines.Frustum(vp) && lines.LineCount() == 12, "Frustum must have twelve edges");
    bool corners = true;
    for (const auto& vertex : lines.Vertices(Depth::Tested))
    {
        const glm::vec4 p = vp * glm::vec4(vertex.position, 1);
        const vec3 ndc = vec3(p) / p.w;
        corners &= std::abs(std::abs(ndc.x) - 1) < 1.e-4f && std::abs(std::abs(ndc.y) - 1) < 1.e-4f &&
                   std::min(std::abs(ndc.z), std::abs(ndc.z - 1)) < 1.e-4f;
    }
    check(corners, "Projected corners must use Vulkan depth [0,1]");
    lines.Clear();
    const vec3 joints[] = {zero, up, up * 2.f};
    const int parents[] = {-1, 0, 1}, invalid[] = {-1, 0, 3};
    check(!lines.Skeleton(joints, invalid, Color::Green) && !lines.LineCount(), "Invalid parent index");
    check(lines.Skeleton(joints, parents, Color::Green, 0) && lines.LineCount() == 2,
          "Parent-child bone links");
    return failures ? 1 : 0;
}

#include "Tutorials/HullCollision.h"
#include <cstdio>

using namespace Eugenix::Vulkan::Tutorial::Hulls;

#define CHECK(expression) \
    if (!(expression)) \
    { \
        std::fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #expression); \
        return 1; \
    }

int main()
{
    const Box a{{0, 0}, {1, 0}, {1, 2}};
    Box b{{2, 0}, {1, 0}, {1, 2}};
    CHECK(!intersect(a, b));
    b.center.x = 1.9f;
    const auto face = intersect(a, b);
    CHECK(face && std::abs(face->depth - .1f) < 1e-5f);
    CHECK(length(face->point - vec2(.95f, 0.f)) < 1e-5f);

    b.right = normalize(vec2(1.f, 1.f));
    b.center = {2.8f, 3.8f};
    CHECK(!intersect(a, b)); // Only a rotated separating axis rejects the pair.
    b.center = {1.8f, 1.f};
    const auto corner = intersect(a, b);
    const auto reverse = intersect(b, a);
    CHECK(corner && reverse && length(corner->normal + reverse->normal) < 1e-5f);
    CHECK(length(corner->point - reverse->point) < 1e-5f);
    b.center += corner->normal * (corner->depth + 1e-5f);
    CHECK(!intersect(a, b));

    // Elastic impact with a stationary hull twice as heavy.
    vec2 v(3, 0), w(0);
    float spin = 0.f, other = 0.f;
    Participant light{v, spin, {1, 0}, 1.f, 1.f};
    Participant heavy{w, other, {-1, 0}, .5f, .5f};
    const vec2 n(1, 0);
    CHECK(resolve(light, heavy, n, 1.f) == 3.f);
    CHECK(v.x == -1.f && w.x == 2.f && spin == 0.f && other == 0.f);
    CHECK(resolve(light, heavy, n, 1.f) == 0.f);

    // Inelastic off-centre strike with tangential sliding.
    v = {1, .6f};
    w = {};
    light.arm.y = heavy.arm.y = .5f;
    CHECK(resolve(light, heavy, n, 0.f) > 0.f);
    CHECK(spin > 0.f && other < 0.f);
    CHECK(length(v + 2.f * w - vec2(1, .6f)) < 1e-5f);
    CHECK(dot(v, v) + 2.f * dot(w, w) + spin * spin + 2.f * other * other < 1.36f);

    // A stranded hull is immovable. Very slow contact does not rebound.
    heavy.inverseMass = heavy.inverseInertia = 0.f;
    light.arm.y = spin = other = 0.f;
    w = {};
    v = {.01f, 0.f};
    CHECK(resolve(light, heavy, n, 1.f) > 0.f);
    CHECK(length(v) == 0.f && length(w) == 0.f);
    return 0;
}

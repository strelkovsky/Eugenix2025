#include "Tutorials/BoatAutopilot.h"
#include <cstdio>

using namespace Eugenix::Vulkan::Tutorial;

#define CHECK(expression) \
    if (!(expression)) \
    { \
        std::fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #expression); \
        return 1; \
    }

int main()
{
    using glm::vec2;
    for (float angle : {0.f, 1.57f, -2.73f})
    {
        const vec2 right(std::cos(angle), std::sin(angle));
        for (float range : {.5f, 2.f, 6.f})
        {
            const BoatRoute::Map map{{.4f, -.3f}, right, {-right.y, right.x}, 101.f / range};
            const vec2 pixel(73.f, -49.f);
            CHECK(glm::distance(map.project(map.unproject(pixel)), pixel) < .001f);
        }
    }

    BoatRoute route;
    route.advance(0, {0, 0}, .05f);
    CHECK(route.add({1, 0}) && route.add({2, 0}) && route.add({1, 0}));
    route.advance(0, {0, 0}, .05f);
    CHECK(route.distance == 1.f && route.remaining == 3.f);
    route.advance(0, {3, 0}, .05f);
    CHECK(route.next == 2 && route.remaining == 2.f);
    route.advance(1, {0, 0}, .05f);
    CHECK(route.next == 2);
    route.advance(1, {1, 0}, .05f);
    CHECK(!route.pending() && route.remaining == 0.f);

    CHECK(route.add({2, 1}) && route.count == 1);
    route.advance(1, {3, 0}, .05f);
    CHECK(route.pending());
    route.undo();
    CHECK(route.count == 0);
    for (size_t i = 0; i < BoatRoute::capacity; ++i)
        CHECK(route.add({float(i), 1}));
    CHECK(!route.add({100, 1}));
    CHECK(route.add({4, 2}, true) && route.count == 1 && route.points[0] == vec2(4, 2));
    BoatAutopilot pilot;
    const auto command = [&](vec2 velocity, float dt = 1.f / 120.f)
    {
        route.advance(0, {0, 0}, .08f);
        return pilot.step(route, {1, 0}, velocity, {0, 0}, 0.f, 1.8f, .5f, .08f, dt);
    };
    pilot.engage(0);
    CHECK(route.add({1, -1}, true));
    const auto right = command({});
    CHECK(right.x > 0.f && right.x <= 1.f && right.y > 0.f && right.y <= 1.f);
    CHECK(route.add({-1, -1}, true));
    CHECK(command({}).y < 0.f);

    // Time alone cannot complete a leg. A pinned hull releases the helm.
    for (int i = 0; i < 61; ++i)
        command({}, .1f);
    CHECK(pilot.mode == BoatAutopilot::Stalled && command({}) == vec2(0));
    pilot.engage(0);
    CHECK(route.add({0, 0}, true));
    CHECK(command({0.f, -.2f}).x < 0.f && pilot.mode == BoatAutopilot::Braking);
    CHECK(command({}) == vec2(0) && pilot.mode == BoatAutopilot::Arrived);
    CHECK(route.add({0, -1}));
    CHECK(command({}) == vec2(0) && !pilot.active());
    return 0;
}

#include "Tutorials/PropellerWash.h"
#include <cstdio>

using namespace Eugenix::Vulkan::Tutorial;
using glm::vec2;

#define CHECK(expression) \
    if (!(expression)) \
    { \
        std::fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #expression); \
        return 1; \
    }

int main()
{
    PropellerWash wash;
    const vec2 stern(.5f, .25f), right(1, 0), current(.1f, 0);
    const auto emit = [&](float throttle, float surge, float yaw)
    {
        wash.emit(stern, right, .08f, throttle, 0.f, .5f * throttle, surge, yaw);
    };
    emit(0.f, .4f, 1.f);
    CHECK(!wash.count);
    emit(1.f, 0.f, 0.f);
    const auto start = wash.packets[0];
    CHECK(start.jet.y > 0.f);
    emit(1.f, .5f, 1.f);
    CHECK(wash.packets[0].source.w < start.source.w && wash.packets[0].jet.w > 0.f);
    emit(-1.f, .5f, 0.f);
    CHECK(wash.packets[0].jet.y < 0.f && wash.packets[1].jet.y > 0.f);

    // Cut power. Water keeps advecting the old jets, not the airborne drops.
    for (int i = 0; i < 30; ++i)
        wash.advance(1.f / 120, current);
    CHECK(wash.count == 3 && wash.launch[0] == stern);
    CHECK(std::abs(wash.packets[0].source.x - .525f) < 1e-5f);
    CHECK(wash.packets[0].source.y < stern.y && wash.packets[1].source.y > stern.y);
    for (int i = 0; i < 48; ++i)
        wash.advance(1.f / 120, current);
    CHECK(!wash.count);

    wash.clear();
    for (int i = 0; i < 240; ++i)
        if (wash.advance(1.f / 120, current))
            emit(1.f, .5f, 0.f);
    CHECK(wash.emitted == 40 && wash.count == wash.capacity);
    return 0;
}

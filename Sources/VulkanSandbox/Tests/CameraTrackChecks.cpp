#include "Render/Capture/CameraTrack.h"
#include <cstdio>

using namespace Eugenix::Vulkan::Capture;

#define CHECK(expression) \
    if (!(expression)) \
    { \
        std::fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #expression); \
        return 1; \
    }

int main()
{
    CameraTrack track;
    CHECK(!track.append({1.0}));
    CHECK(track.append({0.0, {0, 0, 0}, 179, 10, 2, true}));
    CHECK(!track.append({0.0}));
    CHECK(!track.append({1.0, {}, 0, 91}));
    CHECK(!track.append({1.0, {}, std::numeric_limits<float>::infinity()}));
    CHECK(track.append({1.0, {2, 4, 6}, -179, 30, 8, false}));
    CHECK(track.append({2.0, {10, 0, 0}, 40, 0, 9, true}));
    CHECK(track.append({3.0, {12, 0, 0}, 45, 0, 9, false}));
    CHECK(track.duration() == 4.0);
    const auto middle = track.sample(.5, 0);
    CHECK(middle.eye == glm::vec3(1, 2, 3));
    CHECK(middle.yaw == 180 && middle.pitch == 20 && middle.focus == 5 && !middle.cut);
    CHECK(track.sample(1.99, 1).eye.x == 2);
    CHECK(track.sample(2, 1.99).eye.x == 10);
    CHECK(track.sample(3, 1.5).cut);
    CHECK(!track.sample(3, 2).cut);
    CHECK(track.sample(.1, 3).cut);
    CHECK(track.sample(100, 4).eye.x == 12);
    return 0;
}

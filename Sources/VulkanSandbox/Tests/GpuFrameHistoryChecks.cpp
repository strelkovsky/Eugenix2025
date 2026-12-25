#include "GpuFrameHistory.h"
#include <cstdio>

using namespace Eugenix::Vulkan::Timeline;

#define CHECK(expression) \
    if (!(expression)) \
    { \
        std::fprintf(stderr, "Check failed at line %d: %s\n", __LINE__, #expression); \
        return 1; \
    }

struct Frame
{
    size_t number;
    std::optional<double> gpuMs;
};

struct Pass
{
    std::string_view name, suffix;
    struct { unsigned width{}; } groups;
};

int main()
{
    History<Frame> history;
    CHECK(!history.reference());
    history.select(0);
    CHECK(!history.paused());
    history.push({0, {}});
    CHECK(!history.reference() && history.stats().samples == 0);
    for (size_t i = 1; i <= 20; ++i)
        history.push({i, double(i)});
    CHECK(history.stats().samples == 20);
    CHECK(history.stats().p50 == 10 && history.stats().p95 == 19);
    CHECK(history.stats().maximum == 20 && history.stats().peak == 20);
    CHECK(history.reference()->number == 10);
    CHECK(!history.stats().spike(15) && history.stats().spike(16));

    history.select(7);
    history.pin(history.index());
    history.push({21, 1000});
    CHECK(history.paused() && history.selected().number == 7 && history.frames().size() == 21);
    history.resume();
    CHECK(history.selected().number == 20);
    for (size_t i = 21; i <= 260; ++i)
        history.push({i, i == 190 ? 60. : 3.});
    CHECK(history.frames().size() == 120 && history.frames().front().number == 141);
    CHECK(history.selected().number == 260 && history.reference()->number == 7);
    history.select(history.stats().peak);
    CHECK(history.selected().number == 190 && history.stats().maximum == 60);
    history.automatic();
    CHECK(!history.pinned() && history.reference()->gpuMs == 3.);
    history.clear();
    CHECK(history.frames().empty() && !history.reference() && !history.paused());

    const std::vector<Pass> baseline{{"A"}, {"A"}, {"B", "mip 1"}, {"B", "mip 2"}, {"C"}};
    const std::vector<Pass> current{{"B", "mip 2"}, {"A"}, {"C", "", {1}}, {"A"}, {"New"}};
    const auto diff = compare(current, baseline);
    CHECK(diff.matches[0] == 3 && diff.matches[1] == 0 && diff.matches[3] == 1);
    CHECK(!diff.matches[2] && !diff.matches[4]);
    CHECK(diff.removed.size() == 2 && diff.removed[0] == 2 && diff.removed[1] == 4);
    return 0;
}

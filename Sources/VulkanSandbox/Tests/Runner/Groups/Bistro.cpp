#include "../RegisterSample.h"
#include "../../GfxBenchmark/GfxBenchmark.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using namespace Tutorial;
    using Browser::Topic;

    Entries Bistro()
    {
        static constexpr TestEntry entries[] = {
            sample<GfxBenchmark>("81", "GfxBenchmark - Bistro",
                Browser::Tools, Topic::Scenes, "Bistro benchmark"),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups

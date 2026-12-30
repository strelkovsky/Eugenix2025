#include "../RegisterSample.h"
#include "../../DebugDrawApp.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using namespace Tutorial;
    using Browser::Topic;

    Entries DebugDraw()
    {
        static constexpr TestEntry entries[] = {
            sample<DebugDrawApp>("80", "DebugDraw",
                Browser::Tools, Topic::Diagnostics, "Debug draw"),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups

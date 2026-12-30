#include "../RegisterSample.h"
#include "../../SunCourtApp.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using namespace Tutorial;
    using Browser::Topic;

    Entries SunCourt()
    {
        static constexpr TestEntry entries[] = {
            sample<SunCourtApp>("83", "Scene Renderer - Sun Court",
                Browser::Tools, Topic::Scenes, "Sun Court"),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups

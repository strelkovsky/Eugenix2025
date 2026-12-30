#include "../RegisterSample.h"
#include "../../VectorProductApp.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using namespace Tutorial;
    using Browser::Topic;

    Entries Compute()
    {
        static constexpr TestEntry entries[] = {
            sample<VectorProductApp>("82", "Compute - Cooperative Vector",
                Browser::Tools, Topic::Compute, "Cooperative Vector", {64, 1}),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups

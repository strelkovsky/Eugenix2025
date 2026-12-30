#include "Registry.h"

#include <algorithm>
#include <vector>

namespace Eugenix::Vulkan::Runner
{
    Entries samples()
    {
        // Preserve the console and browser order. Publish only after all groups
        // have been appended, so catalog selections keep stable addresses.
        static const auto entries = []
        {
            std::vector<TestEntry> result;
            for (const auto group : {Groups::Basics(), Groups::Original(), Groups::LearnOpenGL(),
                                     Groups::OGLDev(), Groups::Games(), Groups::DebugDraw(),
                                     Groups::Bistro(), Groups::Compute(), Groups::SunCourt(), Groups::GltfViewer()})
                result.insert(result.end(), group.begin(), group.end());
            return result;
        }();

        return entries;
    }

    const TestEntry* findSample(std::string_view key)
    {
        const auto all = samples();
        const auto found = std::ranges::find(all, key, &TestEntry::key);
        return found == all.end() ? nullptr : &*found;
    }
} // namespace Eugenix::Vulkan::Runner

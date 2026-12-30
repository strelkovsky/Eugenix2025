#pragma once

#include "../Browser/Catalog.h"

namespace Eugenix::Vulkan::Runner
{
    using Browser::TestEntry;
    using Entries = std::span<const TestEntry>;

    Entries samples();
    const TestEntry* findSample(std::string_view key);

    namespace Groups
    {
        Entries Basics();
        Entries Original();
        Entries LearnOpenGL();
        Entries OGLDev();
        Entries Games();
        Entries DebugDraw();
        Entries Bistro();
        Entries Compute();
        Entries SunCourt();
        Entries GltfViewer();
    }
} // namespace Eugenix::Vulkan::Runner

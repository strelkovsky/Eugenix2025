#pragma once

#include <cstddef>

namespace Eugenix::Render
{
    // Consecutive runs of each pass-local ID, including the first use. These are not API binds.
    struct RenderQueueRuns
    {
        std::size_t pipelines{}, materials{}, meshes{};
    };

    // Accumulate independent passes for one frame. Only opaque order is selectable here.
    struct RenderQueueStats
    {
        bool sortOpaque = true;
        std::size_t queues{}, opaque{}, transparent{}, moved{};
        RenderQueueRuns submitted, ordered;
        double sortUs{};
    };
} // namespace Eugenix::Render

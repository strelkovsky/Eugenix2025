#pragma once

#include <cstddef>

namespace Eugenix::Render
{
    // Consecutive runs of each pass-local ID, including the first use. These are not API binds.
    struct RenderQueueRuns
    {
        std::size_t pipelines{}, materials{}, meshes{}, batches{};
    };

    // Accumulate independent passes for one frame.
    struct RenderQueueStats
    {
        bool sortOpaque = true;
        bool autoInstance = true;
        bool frustumCulling = true;
        std::size_t tested{}, culled{};
        bool supportsInstancing{};
        std::size_t queues{}, opaque{}, transparent{}, moved{};
        RenderQueueRuns submitted, ordered;
        std::size_t largestBatch{};
        // Upper bound for direct draws if each compatible group becomes one instanced draw.
        std::size_t potentialDrawSavings{};
        std::size_t instancedDraws{}, instancedItems{};
        double sortUs{};

        std::size_t savedDraws() const
        {
            return instancedItems - instancedDraws;
        }
    };
} // namespace Eugenix::Render

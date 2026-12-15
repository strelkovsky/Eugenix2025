#pragma once

#include "RenderItem.h"

#include <cmath>
#include <cstddef>
#include <tuple>

namespace Eugenix::Render
{
    enum class TransparentOrder
    {
        BackToFront,
        Submission
    };

    struct RenderSortKey
    {
        RenderLayer layer;
        uint32_t pipeline;
        uint32_t material;
        uint32_t mesh;
        float distanceSquared;
        std::size_t index;

        static RenderSortKey Make(const RenderItem& item, glm::vec3 eye, glm::vec3 origin, std::size_t index)
        {
            const auto offset = origin - eye;
            const float distance = glm::dot(offset, offset);
            // A NaN must never enter the sort comparator.
            return {item.layer,
                    item.pipeline,
                    item.material,
                    item.mesh,
                    std::isfinite(distance) ? distance : 0.0f,
                    index};
        }

        bool Before(const RenderSortKey& other, TransparentOrder order, bool sortOpaque = true) const
        {
            if (layer != other.layer)
                return layer == RenderLayer::Opaque;

            if (layer == RenderLayer::Transparent)
            {
                if (order == TransparentOrder::BackToFront && distanceSquared != other.distanceSquared)
                    return distanceSquared > other.distanceSquared;
                return index < other.index;
            }

            if (!sortOpaque)
                return index < other.index;

            return std::tie(pipeline, material, mesh, distanceSquared, index) <
                   std::tie(other.pipeline, other.material, other.mesh, other.distanceSquared, other.index);
        }
    };
} // namespace Eugenix::Render

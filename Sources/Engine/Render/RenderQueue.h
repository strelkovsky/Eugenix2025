#pragma once

#include "RenderSortKey.h"
#include "RenderQueueStats.h"

#include <algorithm>
#include <chrono>
#include <ranges>
#include <vector>

namespace Eugenix::Render
{
    // One queue per camera and pass. Only keys move during sorting.
    class RenderQueue
    {
      public:
        void Begin(glm::vec3 eye, std::size_t expectedCount = 0)
        {
            _eye = eye;
            _transparent = 0;
            _items.clear();
            _keys.clear();
            _items.reserve(expectedCount);
            _keys.reserve(expectedCount);
        }

        void Submit(const RenderItem& item, glm::vec3 sortOrigin)
        {
            _keys.push_back(RenderSortKey::Make(item, _eye, sortOrigin, _items.size()));
            _items.push_back(item);
            _transparent += item.layer == RenderLayer::Transparent;
        }

        void Submit(const RenderItem& item)
        {
            Submit(item, glm::vec3(item.model[3]));
        }

        // Consume this view before modifying or sorting the queue again.
        [[nodiscard]] auto Sorted(TransparentOrder order = TransparentOrder::BackToFront,
                                  RenderQueueStats* stats = nullptr) &
        {
            const bool sortOpaque = !stats || stats->sortOpaque;
            const bool useKeys = _items.size() > 1 && (sortOpaque || _transparent != 0);
            if (useKeys)
            {
                using Clock = std::chrono::steady_clock;
                const auto start = stats ? Clock::now() : Clock::time_point{};
                std::sort(_keys.begin(), _keys.end(), [order, sortOpaque](const auto& a, const auto& b)
                          { return a.Before(b, order, sortOpaque); });
                if (stats)
                    stats->sortUs += std::chrono::duration<double, std::micro>(Clock::now() - start).count();
            }

            // Read the original slots when bypassing sorting, even if a previous view sorted the keys.
            auto items = std::views::iota(std::size_t{}, _items.size()) |
                         std::views::transform([this, useKeys](std::size_t i) -> const RenderItem&
                                               { return _items[useKeys ? _keys[i].index : i]; });
            if (stats)
            {
                ++stats->queues;
                stats->transparent += _transparent;
                stats->opaque += _items.size() - _transparent;
                const RenderItem* previous = nullptr;
                std::size_t i = 0;
                for (const auto& item : items)
                {
                    countRun(stats->submitted, i ? &_items[i - 1] : nullptr, _items[i]);
                    countRun(stats->ordered, previous, item);
                    stats->moved += &item != &_items[i];
                    previous = &item;
                    ++i;
                }
            }
            return items;
        }

        [[nodiscard]] auto Sorted(RenderQueueStats& stats,
                                  TransparentOrder order = TransparentOrder::BackToFront) &
        {
            return Sorted(order, &stats);
        }

      private:
        static void countRun(RenderQueueRuns& runs, const RenderItem* previous, const RenderItem& item)
        {
            runs.pipelines += !previous || previous->pipeline != item.pipeline;
            runs.materials += !previous || previous->material != item.material;
            runs.meshes += !previous || previous->mesh != item.mesh;
        }

        std::size_t _transparent{};
        glm::vec3 _eye{};
        std::vector<RenderItem> _items;
        std::vector<RenderSortKey> _keys;
    };
} // namespace Eugenix::Render

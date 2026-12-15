#pragma once

#include "QueueDebug.h"
#include "RenderSortKey.h"
#include "RenderQueueStats.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <ranges>
#include <vector>

namespace Eugenix::Render
{
    enum class QueueSubmission
    {
        Direct,
        MultiDraw
    };

    struct QueueFrustum
    {
        std::optional<Math::Frustum::Planes> planes;

        QueueDebug* debug{};
        bool cull{};

        QueueFrustum() = default;

        QueueFrustum(const glm::mat4& viewProjection, float nearClip, bool enabled,
                     QueueDebug* inspector = nullptr)
            : debug(inspector && inspector->enabled ? inspector : nullptr), cull(enabled)
        {
            if (enabled || debug)
            {
                const auto& volume = debug ? debug->Begin(viewProjection, nearClip) : viewProjection;
                planes = Math::Frustum::ExtractPlanes(volume, nearClip);
            }
        }
    };

    // One queue per camera and pass. Only keys move during sorting.
    class RenderQueue
    {
      public:
        void Begin(glm::vec3 eye, std::size_t expectedCount = 0,
                   QueueSubmission submission = QueueSubmission::Direct, const QueueFrustum& frustum = {})
        {
            _eye = eye;
            _submission = submission;
            _frustum = frustum;
            _tested = _culled = 0;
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

        // Reject before allocating a slot or building a sort key. Unbounded draws use Submit.
        void SubmitBounded(const RenderItem& item, const auto& bounds, glm::vec3 sortOrigin)
        {
            if (_frustum.planes)
            {
                const bool visible = Math::Frustum::Visible(*_frustum.planes, item.model, bounds);
                // Record rejected objects too. With culling off this is a preview only.
                if (_frustum.debug)
                    _frustum.debug->Record(item.model, bounds, visible);
                _tested += _frustum.cull;
                if (_frustum.cull && !visible)
                {
                    ++_culled;
                    return;
                }
            }
            Submit(item, sortOrigin);
        }

        void SubmitBounded(const RenderItem& item, const auto& bounds)
        {
            SubmitBounded(item, bounds, glm::vec3(item.model[3]));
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
                stats->tested += _tested;
                stats->culled += _culled;
                stats->transparent += _transparent;
                stats->opaque += _items.size() - _transparent;
                const RenderItem* previous = nullptr;
                std::size_t i = 0, batchSize = 0;
                for (const auto& item : items)
                {
                    countRun(stats->submitted, i ? &_items[i - 1] : nullptr, _items[i]);
                    if (countRun(stats->ordered, previous, item))
                    {
                        ++batchSize;
                        if (_submission == QueueSubmission::Direct)
                            ++stats->potentialDrawSavings;
                    }
                    else
                        batchSize = 1;
                    stats->largestBatch = std::max(stats->largestBatch, batchSize);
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

        // Each batch is a non-empty view into the ordered items. Keep the outer view alive
        // while consuming its batches, and do not modify or sort the queue in the meantime.
        [[nodiscard]] auto Batches(TransparentOrder order = TransparentOrder::BackToFront,
                                   RenderQueueStats* stats = nullptr) &
        {
            return Sorted(order, stats) | std::views::chunk_by(canBatch);
        }

        [[nodiscard]] auto Batches(RenderQueueStats& stats,
                                   TransparentOrder order = TransparentOrder::BackToFront) &
        {
            return Batches(order, &stats);
        }

      private:
        static bool canBatch(const RenderItem& a, const RenderItem& b)
        {
            return a.layer == RenderLayer::Opaque && b.layer == RenderLayer::Opaque && a.batchable &&
                   b.batchable && a.pipeline == b.pipeline && a.material == b.material && a.mesh == b.mesh;
        }

        // Return whether the item extends the preceding batch.
        static bool countRun(RenderQueueRuns& runs, const RenderItem* previous, const RenderItem& item)
        {
            runs.pipelines += !previous || previous->pipeline != item.pipeline;
            runs.materials += !previous || previous->material != item.material;
            runs.meshes += !previous || previous->mesh != item.mesh;
            const bool joined = previous && canBatch(*previous, item);
            runs.batches += !joined;
            return joined;
        }

        QueueSubmission _submission = QueueSubmission::Direct;
        QueueFrustum _frustum;
        std::size_t _tested{}, _culled{};
        std::size_t _transparent{};
        glm::vec3 _eye{};
        std::vector<RenderItem> _items;
        std::vector<RenderSortKey> _keys;
    };
} // namespace Eugenix::Render

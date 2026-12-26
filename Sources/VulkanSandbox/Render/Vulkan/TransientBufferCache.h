#pragma once

#include <memory>
#include "TransientBufferPool.h"

namespace Eugenix::Vulkan
{
    // One active set per frame slot. A set can enter the shared LRU only when
    // its owner reacquires that slot after the fence. No other slot is detached.
    class TransientBufferCache
    {
      public:
        enum class Change { Unchanged, Released, Created, Reused };

        struct Stats
        {
            VkDeviceSize resident{}, idle{}, freed{};
            size_t hits{}, evictions{};
        };

        void resize(size_t slots) { _active.resize(slots); }

        void clear()
        {
            _active.clear();
            _idle.clear();
            _stats = {};
        }

        const Stats& stats() const { return _stats; }
        TransientBufferPool& operator[](size_t slot) { return *_active[slot].pool; }
        const TransientBufferPool& operator[](size_t slot) const { return *_active[slot].pool; }
        bool bound(size_t slot) const { return slot < _active.size() && _active[slot].pool; }

        Result<Change> bind(size_t slot, VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                            const std::vector<GraphTransientBuffer>& requests, bool reuse, uint64_t submission,
                            auto&& reserve, std::source_location origin = std::source_location::current())
        {
            auto& current = _active[slot];
            if (current.pool ? current.pool->matches(requests, reuse) : requests.empty())
            {
                current.last = submission;
                reserve(0);
                return Change::Unchanged;
            }

            if (current.pool)
            {
                _stats.idle += current.pool->layout().bytes;
                _idle.push_back(std::move(current));
            }
            if (requests.empty())
            {
                reserve(0);
                return Change::Released;
            }

            // Match the complete compiled access ranges and aliasing policy.
            // Preferring the most recent copy leaves colder copies first in line.
            auto hit = _idle.end();
            for (auto it = _idle.begin(); it != _idle.end(); ++it)
                if ((hit == _idle.end() || it->last > hit->last) && it->pool->matches(requests, reuse))
                    hit = it;

            current.last = submission;
            if (hit != _idle.end())
            {
                current.id = hit->id;
                current.pool = std::move(hit->pool);
                _idle.erase(hit);
                _stats.idle -= current.pool->layout().bytes;
                ++_stats.hits;
                reserve(0);
                return Change::Reused;
            }

            auto pool = std::make_unique<TransientBufferPool>();
            EX_TRY(pool->rebuild(device, properties, requests, reuse, reserve, origin));
            _stats.resident += pool->layout().bytes;
            current.id = ++_nextSet;
            current.pool = std::move(pool);
            return Change::Created;
        }

        void visitSets(auto&& visit) const
        {
            for (size_t i = 0; i < _active.size(); ++i)
                if (const auto& entry = _active[i]; entry.pool)
                    visit(entry.id, entry.pool->layout().bytes, i, entry.pool->allocationLayout());
            for (const auto& entry : _idle)
                visit(entry.id, entry.pool->layout().bytes, SIZE_MAX, entry.pool->allocationLayout());
        }

        uint64_t oldest() const
        {
            return _idle.empty() ? UINT64_MAX : std::ranges::min_element(_idle, {}, &Entry::last)->last;
        }

        VkDeviceSize releaseOldest()
        {
            const auto it = std::ranges::min_element(_idle, {}, &Entry::last);
            const auto bytes = it->pool->layout().bytes;
            _stats.resident -= bytes;
            _stats.idle -= bytes;
            _stats.freed += bytes;
            ++_stats.evictions;
            _idle.erase(it);
            return bytes;
        }

      private:
        struct Entry
        {
            uint64_t last{}, id{};
            std::unique_ptr<TransientBufferPool> pool;
        };

        std::vector<Entry> _active, _idle;
        Stats _stats;
        uint64_t _nextSet{};
    };
} // namespace Eugenix::Vulkan

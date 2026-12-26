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
            _serial = 0;
        }

        const Stats& stats() const { return _stats; }
        TransientBufferPool& operator[](size_t slot) { return *_active[slot].pool; }
        const TransientBufferPool& operator[](size_t slot) const { return *_active[slot].pool; }
        bool bound(size_t slot) const { return slot < _active.size() && _active[slot].pool; }

        Result<Change> bind(size_t slot, VkDevice device, const VkPhysicalDeviceMemoryProperties& properties,
                            const std::vector<GraphTransientBuffer>& requests, bool reuse, VkDeviceSize limit,
                            auto&& beforeFree, std::source_location origin = std::source_location::current())
        {
            auto& current = _active[slot];
            ++_serial;
            if (current.pool ? current.pool->matches(requests, reuse) : requests.empty())
            {
                current.last = _serial;
                trim(limit, beforeFree);
                return Change::Unchanged;
            }

            if (current.pool)
            {
                _stats.idle += current.pool->layout().bytes;
                _idle.push_back(std::move(current));
            }
            if (requests.empty())
            {
                trim(limit, beforeFree);
                return Change::Released;
            }

            // Match the complete compiled access ranges and aliasing policy.
            // Preferring the most recent copy leaves colder copies first in line.
            auto hit = _idle.end();
            for (auto it = _idle.begin(); it != _idle.end(); ++it)
                if ((hit == _idle.end() || it->last > hit->last) && it->pool->matches(requests, reuse))
                    hit = it;

            current.last = _serial;
            if (hit != _idle.end())
            {
                current.pool = std::move(hit->pool);
                _idle.erase(hit);
                _stats.idle -= current.pool->layout().bytes;
                ++_stats.hits;
                trim(limit, beforeFree);
                return Change::Reused;
            }

            auto pool = std::make_unique<TransientBufferPool>();
            EX_TRY(pool->rebuild(device, properties, requests, reuse, [&](VkDeviceSize bytes)
            {
                // Use actual requirements and free idle memory before vkAllocateMemory.
                trim(limit > bytes ? limit - bytes : 0, beforeFree);
            }, origin));
            _stats.resident += pool->layout().bytes;
            current.pool = std::move(pool);
            return Change::Created;
        }

      private:
        struct Entry
        {
            uint64_t last{};
            std::unique_ptr<TransientBufferPool> pool;
        };

        void trim(VkDeviceSize limit, auto&& beforeFree)
        {
            while (_stats.resident > limit && !_idle.empty())
            {
                const auto oldest = std::ranges::min_element(_idle, {}, &Entry::last);
                const auto bytes = oldest->pool->layout().bytes;
                beforeFree(bytes, oldest->last);
                _stats.resident -= bytes;
                _stats.idle -= bytes;
                _stats.freed += bytes;
                ++_stats.evictions;
                _idle.erase(oldest);
            }
        }

        std::vector<Entry> _active, _idle;
        Stats _stats;
        uint64_t _serial{};
    };
} // namespace Eugenix::Vulkan

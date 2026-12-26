#pragma once

#include <deque>
#include <memory>
#include <string>
#include <vector>
#include "GraphMemoryManager.h"
#include "GraphHeapLayout.h"

namespace Eugenix::Vulkan
{
    struct GraphMemoryContext
    {
        uint32_t width{}, height{}, slots{};
        std::string submission, shading, ao, bloom;
        uint32_t effects{};
        bool operator==(const GraphMemoryContext&) const = default;
    };

    // Post-balance snapshots only. No entry retains Vulkan handles or a reference
    // to the pools, so a selected frame survives eviction, resize and slot reuse.
    class GraphMemoryProfiler
    {
      public:
        using Pool = GraphMemoryManager::Pool;
        using Stats = GraphMemoryManager::Stats;
        enum class State { Active, Pending, Cached };
        enum class Action { Allocate, Cache, Reuse, Evict, Reset };

        // A binding covers a byte interval in one allocation during an inclusive
        // range of compiled passes. One view may have several disjoint lifetimes.
        struct Binding
        {
            size_t allocation{};
            VkDeviceSize offset{}, bytes{};
            std::string name;
            size_t first{}, last{};
            std::string beginPass, endPass;
            bool operator==(const Binding&) const = default;
        };
        using Bindings = std::vector<Binding>;
        using Owners = std::shared_ptr<const Bindings>;

        struct Block
        {
            Pool pool;
            uint64_t id;
            VkDeviceSize bytes;
            State state;
            size_t slot, count;
            Owners owners;
            GraphHeapSnapshot layout;

            bool operator==(const Block& other) const
            {
                return pool == other.pool && id == other.id && bytes == other.bytes && state == other.state &&
                       slot == other.slot && count == other.count &&
                       (layout == other.layout || (layout && other.layout && *layout == *other.layout)) &&
                       (owners == other.owners || (owners && other.owners && *owners == *other.owners));
            }
        };
        using Map = std::vector<Block>;

        struct Frame
        {
            uint64_t number{};
            Stats stats{};
            std::shared_ptr<const Map> blocks;
            VkDeviceSize added{}, evicted{};
            GraphMemoryContext context;
        };

        struct Event
        {
            uint64_t frame;
            Action action;
            Block block;
        };

        struct Totals
        {
            uint64_t frames{}, allocations{}, evictions{}, reuses{}, maps{};
            VkDeviceSize allocated{}, evicted{}, reset{}, peak{};
        };

        static constexpr size_t capacity = 600;
        static constexpr size_t eventCapacity = 128;

        size_t size() const { return _frames.size(); }
        const Frame& at(size_t index) const { return _frames[(_first + index) % capacity]; }
        const Frame& latest() const { return at(size() - 1); }
        const auto& events() const { return _events; }
        const Totals& totals() const { return _totals; }

        void resetImages() { _reset = true; }

        // Reuse scratch storage on every frame. Retain a new immutable map only
        // when a block changes ownership, state or identity.
        void sample(uint64_t number, Stats stats, auto&& visit, GraphMemoryContext context = {})
        {
            if (_frames.empty())
                _frames.reserve(capacity);
            _scratch.clear();
            visit(_scratch);
            // Idle heaps and sets retain their last compiled bindings. Look up by
            // stable pool ID, never by a recycled heap index or frame slot.
            if (size())
                for (auto& block : _scratch)
                    if (!block.owners)
                        if (const auto* old = find(*latest().blocks, block))
                            block.owners = old->owners;
            Frame frame{number, stats};
            frame.context = std::move(context);
            if (!size() || _scratch != *latest().blocks)
            {
                if (size())
                    compare(frame, *latest().blocks);
                else
                    for (const auto& block : _scratch)
                        record(frame, Action::Allocate, block);

                frame.blocks = std::make_shared<const Map>(_scratch);
                ++_totals.maps;
            }
            else
                frame.blocks = latest().blocks;
            _reset = false;
            ++_totals.frames;
            _totals.peak = std::max(_totals.peak, stats.resident.total());
            if (size() < capacity)
                _frames.push_back(std::move(frame));
            else
            {
                _frames[_first] = std::move(frame);
                _first = (_first + 1) % capacity;
            }
        }

      private:
        static const Block* find(const Map& map, const Block& key)
        {
            for (const auto& block : map)
                if (block.pool == key.pool && block.id == key.id)
                    return &block;
            return nullptr;
        }

        void compare(Frame& frame, const Map& previous)
        {
            for (const auto& block : previous)
                if (!find(_scratch, block))
                    record(frame, _reset && block.pool == Pool::Images ? Action::Reset : Action::Evict, block);

            for (const auto& block : _scratch)
            {
                const auto* old = find(previous, block);
                if (!old)
                    record(frame, Action::Allocate, block);
                else if (old->state != State::Active && block.state == State::Active)
                    record(frame, Action::Reuse, block);
                else if (old->state == State::Active && block.state != State::Active)
                    record(frame, Action::Cache, block);
            }
        }

        void record(Frame& frame, Action action, const Block& block)
        {
            if (_events.size() == eventCapacity)
                _events.pop_front();
            _events.push_back({frame.number, action, block});
            switch (action)
            {
            case Action::Allocate:
                frame.added += block.bytes;
                _totals.allocated += block.bytes;
                ++_totals.allocations;
                break;
            case Action::Evict:
                frame.evicted += block.bytes;
                _totals.evicted += block.bytes;
                ++_totals.evictions;
                break;
            case Action::Reset:
                _totals.reset += block.bytes;
                break;
            case Action::Reuse:
                ++_totals.reuses;
                break;
            case Action::Cache:
                break;
            }
        }

        Map _scratch;
        std::vector<Frame> _frames;
        std::deque<Event> _events;
        Totals _totals;
        size_t _first{};
        bool _reset{};
    };
} // namespace Eugenix::Vulkan

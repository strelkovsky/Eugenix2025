#pragma once

#include <deque>
#include <map>
#include <utility>
#include "DrawTrace.h"
#include "Render/Vulkan/MemoryTracker.h"

namespace Eugenix::Vulkan
{
    // One entry per logical binding, in CPU recording order. Barriers and transfers are interleaved
    // with the draw trace using the number of preceding commands, including passes with no draws.
    class ResourceHistory
    {
      public:
        using Op = ResourceEvents::Op;
        using Event = ResourceEvents::Event;
        enum class Access { Read, Write, Storage, Barrier, Global, ReadWrite };
        static constexpr size_t capacity = 60, budget = 131072;

        struct Link
        {
            Access access{};
            size_t order{}, pass{}, index{};
            const DrawTrace::Resource* binding{}; // Owned by the same immutable Frame.
        };

        struct Item
        {
            uint64_t allocation{}, bytes{};
            std::source_location origin;
            bool image{};
            std::vector<Link> links;
            size_t reads{}, writes{}, storage{}, barriers{};

            void add(Link link)
            {
                links.push_back(link);
                reads += link.access == Access::Read || link.access == Access::ReadWrite;
                writes += link.access == Access::Write || link.access == Access::ReadWrite;
                storage += link.access == Access::Storage;
                barriers += link.access == Access::Barrier;
            }
        };

        struct Frame
        {
            DrawTrace::Frame calls;
            std::map<std::string, Item, std::less<>> items;
            std::vector<Event> events;
            std::vector<Link> global;
            size_t omitted{}, weight{};

            Frame() = default;
            Frame(const Frame&) = delete;
            Frame& operator=(const Frame&) = delete;
        };

        size_t size() const { return _frames.size(); }
        const Frame& at(size_t index) const { return _frames[index]; }
        void clear()
        {
            _frames.clear();
            _weight = 0;
        }

        // Catalog names and allocation IDs survive handle reuse. No objects in the history own GPU memory.
        void push(DrawTrace::Frame calls, const ResourceEvents& log, const auto& catalog,
                  const Memory::Snapshot& snapshot)
        {
            auto& f = _frames.emplace_back();
            f.calls = std::move(calls);
            f.omitted = log.omitted + f.calls.omitted;
            std::unordered_map<VkImage, Item*> images;
            std::unordered_map<VkBuffer, Item*> buffers;
            for (const auto& entry : catalog)
            {
                auto& item = f.items[entry.name];
                item.image = entry.image != nullptr;
                if (item.image)
                    images.emplace(entry.image->handle(), &item);
                else
                    buffers.emplace(entry.buffer->handle(), &item);
            }
            const auto find = [&](VkImage image, VkBuffer buffer) -> Item*
            {
                if (image)
                {
                    const auto it = images.find(image);
                    return it == images.end() ? nullptr : it->second;
                }
                const auto it = buffers.find(buffer);
                return it == buffers.end() ? nullptr : it->second;
            };
            for (const auto& a : snapshot.allocations)
                if (auto* item = find(a.resource.image, a.resource.buffer))
                {
                    item->allocation = a.id;
                    item->bytes = a.bytes;
                    item->origin = a.resource.origin;
                }

            size_t order = 0, next = 0;
            for (size_t i = 0; i <= f.calls.rows.size(); ++i)
            {
                while (next < log.events.size() && log.events[next].before <= i)
                {
                    auto event = log.events[next++];
                    auto* item = find(event.image, event.buffer);
                    if (!item && event.op != Op::Global)
                        continue;
                    event.image = {};
                    event.buffer = {};
                    Link link{access(event.op), order++, event.pass, f.events.size()};
                    f.events.push_back(event);
                    if (item)
                        item->add(link);
                    else
                        f.global.push_back(link);
                }
                if (i == f.calls.rows.size())
                    break;

                const auto& row = f.calls.rows[i];
                const auto bind = [&](const DrawTrace::Resource& r)
                {
                    if (r.name.empty())
                        return;
                    auto usage = r.access == DrawTrace::Access::Storage ? Access::Storage :
                                 r.access == DrawTrace::Access::Target ? Access::Write : Access::Read;
                    if (r.role == DrawTrace::Role::Attachment)
                    {
                        const unsigned bit = 1u << r.slot;
                        const bool read = (row.attachmentReads & bit) != 0;
                        const bool write = (row.attachmentWrites & bit) != 0;
                        if (!read && !write)
                            return;
                        usage = read && write ? Access::ReadWrite : read ? Access::Read : Access::Write;
                    }
                    if (auto it = f.items.find(r.name); it != f.items.end())
                        it->second.add({usage, order++, row.pass + 1, i, &r});
                };
                for (const auto& r : row.resources)
                    bind(r);
                for (const auto& r : f.calls.passes[row.pass].targets)
                    if (!r.resolve)
                        bind(r);
            }
            f.weight = order + f.items.size() + f.calls.rows.size() + f.calls.passes.size();
            _weight += f.weight;
            while (_frames.size() > 1 && (_frames.size() > capacity || _weight > budget))
            {
                _weight -= _frames.front().weight;
                _frames.pop_front();
            }
        }

      private:
        std::deque<Frame> _frames;
        size_t _weight{};

        static Access access(Op op)
        {
            switch (op)
            {
                case Op::Load:
                case Op::CopyRead:
                case Op::BlitRead: return Access::Read;
                case Op::Barrier: return Access::Barrier;
                case Op::Global: return Access::Global;
                default: return Access::Write;
            }
        }
    };
} // namespace Eugenix::Vulkan

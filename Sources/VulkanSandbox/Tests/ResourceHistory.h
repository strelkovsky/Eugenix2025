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
            VkDeviceSize bindingOffset{}, bindingBytes{};
            std::source_location origin;
            bool image{};
            VkFormat transientFormat{};
            uint32_t memoryType{};
            std::vector<Link> links;
            size_t reads{}, writes{}, storage{}, barriers{};

            // A packed image has both a backing allocation size and a physical range.
            uint64_t liveBytes() const { return image && bindingBytes ? bindingBytes : bytes; }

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
            std::vector<Link> global, swapchain;
            size_t omitted{}, weight{};
            ResourceEvents::BarrierStats barriers;

            // Half-open byte intervals for buffers and one layer interval per image mip.
            void ranges(const Item& item, const Link& link, auto range) const
            {
                const auto* r = link.binding;
                const auto* e = r ? nullptr : &events[link.index];
                if (item.image)
                {
                    const auto mip = r ? r->mip : e->mip;
                    const auto levels = r ? r->levels : e->levels;
                    const auto layer = r ? r->layer : e->layer;
                    const auto layers = r ? r->layers : e->layers;
                    for (unsigned j = 0; j < levels; ++j)
                    {
                        const uint64_t first = (uint64_t(mip + j) << 32) + layer;
                        range(first, first + layers);
                    }
                }
                else
                {
                    const auto offset = r ? r->offset : e->offset;
                    const auto bytes = e ? e->bytes : r->bytes;
                    // A descriptor or vertex stream has a known base but not a measured shader footprint.
                    range(offset, bytes && bytes < UINT64_MAX - offset ? offset + bytes : UINT64_MAX);
                }
            }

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
            f.barriers = log.barriers;
            std::unordered_map<VkImage, Item*> images;
            std::unordered_map<VkBuffer, Item*> buffers;
            for (const auto& entry : catalog)
            {
                auto& item = f.items[entry.name];
                item.image = entry.image != nullptr;
                item.transientFormat = entry.transientFormat;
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
            {
                const auto attach = [&](Item* item)
                {
                    if (!item)
                        return;
                    item->allocation = a.id;
                    item->bytes = a.bytes;
                    item->memoryType = a.type;
                    item->origin = a.resource.origin;
                };
                attach(find(a.resource.image, a.resource.buffer));
                for (const auto& binding : a.resource.bindings)
                    if (auto* item = find({}, binding.buffer))
                    {
                        attach(item);
                        item->bindingOffset = binding.offset;
                        item->bindingBytes = binding.bytes;
                    }
                for (const auto& binding : a.resource.images)
                    if (auto* item = find(binding.image, {}))
                    {
                        attach(item);
                        item->bindingOffset = binding.offset;
                        item->bindingBytes = binding.bytes;
                    }
                if (a.resource.alias)
                    attach(find(a.resource.alias, {}));
            }

            size_t order = 0, next = 0;
            for (size_t i = 0; i <= f.calls.rows.size(); ++i)
            {
                while (next < log.events.size() && log.events[next].before <= i)
                {
                    auto event = log.events[next++];
                    auto* item = find(event.image, event.buffer);
                    if (!item && !event.swapchain && event.op != Op::Global)
                        continue;
                    event.image = {};
                    event.buffer = {};
                    Link link{access(event.op), order++, event.pass, f.events.size()};
                    f.events.push_back(event);
                    if (item)
                        item->add(link);
                    else if (event.swapchain)
                        f.swapchain.push_back(link);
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
                                 r.access == DrawTrace::Access::ReadWrite ? Access::ReadWrite :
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
                case Op::BufferBarrier:
                case Op::Barrier: return Access::Barrier;
                case Op::Global: return Access::Global;
                default: return Access::Write;
            }
        }
    };
} // namespace Eugenix::Vulkan

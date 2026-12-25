#pragma once

#include <algorithm>
#include <map>
#include <string_view>
#include "Render/Vulkan/PipelineCatalog.h"

namespace Eugenix::Vulkan
{
    // One row per recorded command, including indirect batches. No GPU readback.
    class DrawTrace
    {
      public:
        enum class Kind { Draw, Indexed, Indirect, Count, Mesh, Dispatch };
        enum class Access { Storage, Input, Target };
        enum class Role { Attachment, Vertex, Index, Descriptor, Arguments, Counter };

        static constexpr size_t limit = 16384;
        static constexpr const char* name(Kind kind)
        {
            constexpr const char* names[] = {"Draw", "DrawIndexed", "DrawIndexedIndirect",
                                             "DrawIndexedIndirectCount", "DrawMeshTasksIndirectEXT", "Dispatch"};
            return names[size_t(kind)];
        }

        struct Resource
        {
            Role role{};
            Access access{};
            uint32_t slot{}, mip{}, layer{};
            VkDeviceSize offset{};
            VkImage image{};
            VkBuffer buffer{};
            std::string name;
            uint32_t element{};
        };

        struct Pass
        {
            std::string name, suffix;
            bool screen{};
            std::vector<Resource> targets;
        };

        struct Command
        {
            Kind kind{};
            uint32_t count{}, instances{}, first{}, firstInstance{};
            int32_t base{};
            VkExtent3D groups{};
            uint32_t stride{};
            VkDeviceSize offset{}, countOffset{};

            bool indirect() const { return kind == Kind::Indirect || kind == Kind::Count || kind == Kind::Mesh; }
            bool indexed() const { return kind == Kind::Indexed || kind == Kind::Indirect || kind == Kind::Count; }
        };

        struct Row
        {
            size_t pass{};
            uint64_t pipeline{};
            std::string shader;
            Command command;
            VkIndexType indexType{};
            std::vector<Resource> resources;
        };

        struct Frame
        {
            uint64_t number{};
            size_t dispatches{}, indirect{}, omitted{};
            std::vector<Pass> passes;
            std::vector<Row> rows;
        };

        const Frame& frame() const { return _frame; }
        bool recording() const { return _recording; }
        bool active() const { return _active; }

        void start(uint64_t number)
        {
            _frame.number = number;
            _frame.passes.clear();
            _frame.rows.clear();
            _frame.dispatches = _frame.indirect = _frame.omitted = 0;
            _recording = true;
        }

        void begin(std::string_view label)
        {
            if (!_recording)
                return;
            _active = true;
            _frame.passes.emplace_back().name = label;
        }

        void end() { _active = false; }

        void suffix(std::string text)
        {
            if (_active)
                _frame.passes.back().suffix = std::move(text);
        }

        void screen()
        {
            if (_active)
                _frame.passes.back().screen = true;
        }

        void image(VkImage handle, Access access, uint32_t mip, uint32_t layer, int binding)
        {
            if (!_active || !handle)
                return;
            auto& targets = _frame.passes.back().targets;
            if (binding < 0)
            {
                if (std::ranges::any_of(targets, [&](const auto& r)
                    { return r.image == handle && r.mip == mip && r.layer == layer; }))
                    return;
                targets.push_back({Role::Attachment, access, 0, mip, layer, 0, handle});
            }
            else
            {
                // Slots 8..11 in the image array map to the four elements of binding 13.
                auto& item = _descriptors.emplace_back();
                item.role = Role::Descriptor;
                item.access = access;
                item.slot = uint32_t(std::min(binding, 13));
                item.element = uint32_t(binding) - item.slot;
                item.mip = mip;
                item.layer = layer;
                item.image = handle;
            }
        }

        void buffer(VkBuffer handle, Access access, uint32_t binding, VkDeviceSize offset = 0)
        {
            if (_active && handle)
                _descriptors.push_back({Role::Descriptor, access, binding, 0, 0, offset, {}, handle});
        }

        void vertex(uint32_t slot, VkBuffer handle, VkDeviceSize offset)
        {
            if (_active)
                _streams[slot] = {Role::Vertex, Access::Input, slot, 0, 0, offset, {}, handle};
        }

        void index(VkBuffer handle, VkDeviceSize offset, VkIndexType type)
        {
            if (!_active)
                return;
            _index = {Role::Index, Access::Input, 0, 0, 0, offset, {}, handle};
            _indexType = type;
        }

        void bind(const Pipelines::Catalog& catalog, VkPipeline pipeline)
        {
            if (!_active)
                return;
            _descriptors.clear();
            _pipeline = pipeline;
            const auto it = catalog.live().find(pipeline);
            auto& label = _frame.passes.back().name;
            if (label.empty() && it != catalog.live().end() && !it->second.stages.empty())
                label = it->second.stages.back().name;
        }

        void record(const Pipelines::Catalog& catalog, Command command, VkBuffer arguments = {}, VkBuffer counter = {})
        {
            if (!_active)
                return;
            if (_frame.rows.size() == limit)
            {
                ++_frame.omitted;
                return;
            }
            auto& row = _frame.rows.emplace_back();
            row.pass = _frame.passes.size() - 1;
            row.command = command;
            _frame.dispatches += command.kind == Kind::Dispatch;
            _frame.indirect += command.indirect();
            if (const auto it = catalog.live().find(_pipeline); it != catalog.live().end())
            {
                const auto& p = it->second;
                row.pipeline = p.id;
                if (!p.stages.empty())
                    row.shader = p.stages.back().name;
                for (const auto& stream : p.state.streams)
                    if (const auto v = _streams.find(stream.binding); v != _streams.end())
                        row.resources.push_back(v->second);
            }
            if (command.indexed() && _index.buffer)
            {
                row.indexType = _indexType;
                row.resources.push_back(_index);
            }
            if (arguments)
                row.resources.push_back({Role::Arguments, Access::Input, 0, 0, 0, command.offset, {}, arguments});
            if (counter)
                row.resources.push_back({Role::Counter, Access::Input, 0, 0, 0, command.countOffset, {}, counter});
            row.resources.insert(row.resources.end(), _descriptors.begin(), _descriptors.end());
        }

        // Resolve before frame storage rotates. A frozen trace owns its labels, never Vulkan handles.
        void finish(const auto& images, const auto& buffers)
        {
            const auto resolve = [&](Resource& r)
            {
                if (r.image)
                {
                    if (auto it = images.find(r.image); it != images.end())
                        r.name = *it->second;
                }
                else if (auto it = buffers.find(r.buffer); it != buffers.end())
                    r.name = *it->second;
                r.image = {};
                r.buffer = {};
            };
            for (auto& pass : _frame.passes)
                for (auto& r : pass.targets)
                    resolve(r);
            for (auto& row : _frame.rows)
                for (auto& r : row.resources)
                    resolve(r);
            _recording = _active = false;
            _streams.clear();
            _descriptors.clear();
            _index = {};
            _pipeline = {};
        }

      private:
        Frame _frame;
        bool _recording{}, _active{};
        VkPipeline _pipeline{};
        std::map<uint32_t, Resource> _streams;
        Resource _index;
        VkIndexType _indexType{};
        std::vector<Resource> _descriptors;
    };
} // namespace Eugenix::Vulkan

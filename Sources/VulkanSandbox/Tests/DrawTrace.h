#pragma once

#include <algorithm>
#include <map>
#include <utility>
#include "Render/Vulkan/ResourceEvents.h"
#include <string_view>
#include "Render/Vulkan/PipelineCatalog.h"

namespace Eugenix::Vulkan
{
    // One row per recorded command, including indirect batches. No GPU readback.
    class DrawTrace
    {
      public:
        enum class Kind { Draw, Indexed, Indirect, Count, Mesh, Dispatch };
        enum class Access { Storage, Input, Target, ReadWrite };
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
            uint32_t levels{1}, layers{1};
            bool resolve{};
            VkDeviceSize bytes{}; // Zero means an unknown shader footprint.
        };

        struct Pass
        {
            std::string name, suffix;
            bool screen{}, screenLoad{};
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
            // Color slots 0..3, depth/stencil in bit 4. The sandbox uses static attachment state.
            unsigned attachmentReads{}, attachmentWrites{31};

            void attachments(const auto& state)
            {
                const auto& d = state.depth;
                const auto modifies = [](const VkStencilOpState& face)
                {
                    return face.writeMask && (face.passOp != VK_STENCIL_OP_KEEP || face.failOp != VK_STENCIL_OP_KEEP ||
                                              face.depthFailOp != VK_STENCIL_OP_KEEP);
                };
                const bool stencilWrite = d.stencilTestEnable && (modifies(d.front) || modifies(d.back));
                attachmentReads = d.depthTestEnable || d.stencilTestEnable ? 16u : 0u;
                attachmentWrites = (d.depthTestEnable && d.depthWriteEnable) || stencilWrite ? 16u : 0u;
                for (unsigned i = 0; i < state.blend.size() && i < 4; ++i)
                {
                    const auto& color = state.blend[i];
                    if (color.colorWriteMask)
                    {
                        attachmentWrites |= 1u << i;
                        if (color.blendEnable)
                            attachmentReads |= 1u << i;
                    }
                }
            }
        };

        struct Frame
        {
            uint64_t number{};
            size_t dispatches{}, indirect{}, omitted{};
            std::vector<Pass> passes;
            std::vector<Row> rows;
        };

        const Frame& frame() const { return _frame; }
        Frame take() { return std::exchange(_frame, {}); }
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
            ResourceEvents::inPass(_frame.passes.size());
        }

        void end()
        {
            _active = false;
            ResourceEvents::inPass(0);
        }

        void suffix(std::string text)
        {
            if (_active)
                _frame.passes.back().suffix = std::move(text);
        }

        void screen(bool load = false)
        {
            if (_active)
            {
                _frame.passes.back().screen = true;
                _frame.passes.back().screenLoad = load;
            }
        }

        void image(VkImage handle, Access access, uint32_t mip, uint32_t layer, int binding,
                   uint32_t levels = 1, uint32_t layers = 1, bool resolve = false, bool depth = false)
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
                targets.back().slot = depth ? 4u : uint32_t(targets.size() - 1);
                targets.back().resolve = resolve;
                targets.back().layers = layers;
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
                item.levels = levels;
                item.layers = layers;
            }
        }

        void buffer(VkBuffer handle, Access access, uint32_t binding, VkDeviceSize offset = 0, VkDeviceSize bytes = 0)
        {
            if (_active && handle)
            {
                _descriptors.push_back({Role::Descriptor, access, binding, 0, 0, offset, {}, handle});
                _descriptors.back().bytes = bytes;
            }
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
            ResourceEvents::commands(_frame.rows.size());
            row.command = command;
            _frame.dispatches += command.kind == Kind::Dispatch;
            _frame.indirect += command.indirect();
            if (const auto it = catalog.live().find(_pipeline); it != catalog.live().end())
            {
                const auto& p = it->second;
                row.pipeline = p.id;
                if (!_frame.passes.back().targets.empty())
                    row.attachments(p.state);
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
            {
                row.resources.push_back({Role::Arguments, Access::Input, 0, 0, 0, command.offset, {}, arguments});
                const auto bytes = command.kind == Kind::Mesh ? sizeof(VkDrawMeshTasksIndirectCommandEXT) :
                                                               sizeof(VkDrawIndexedIndirectCommand);
                if (command.count)
                    row.resources.back().bytes = VkDeviceSize(command.count - 1) * command.stride + bytes;
            }
            if (counter)
            {
                row.resources.push_back({Role::Counter, Access::Input, 0, 0, 0, command.countOffset, {}, counter});
                row.resources.back().bytes = sizeof(uint32_t);
            }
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

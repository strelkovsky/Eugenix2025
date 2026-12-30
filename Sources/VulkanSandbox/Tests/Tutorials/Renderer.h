#pragma once
#include <array>
#include <span>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <compare>
#include <string>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include "../VulkanSampleApp.h"
#include "DescriptorHeaps.h"
#include "TextureTable.h"
#include "Render/Debug/DebugDraw.h"
#include "Render/Vulkan/Texture.h"
#include "Render/Vulkan/GraphImageLayouts.h"
#include "Render/Vulkan/DynamicUniformBuffer.h"
#include "Render/Vulkan/Pipeline.h"

namespace Eugenix::Vulkan::Tutorial
{
    using namespace glm;
    namespace fs = std::filesystem;
    struct Vertex
    {
        vec4 position, normal, uv, weights{};
        ivec4 joints{};

        Vertex(vec3 p, vec3 n, vec2 tex) : position(p, 1), normal(n, 0), uv(tex, 0, 0) {}
    };

    static_assert(sizeof(Vertex) == 80);

    struct Scene
    {
        mat4 vp{1}, inverseVP{1};
        vec4 eye{};
        ivec4 options{};
    };

    struct Push
    {
        mat4 model{1};
        vec4 color{1}, params{};
        ivec4 mode{};
    };

    using Pipelines::Blend;
    using Pipelines::Program;
    using Pipelines::Stencil;
    using Pipelines::VertexLayout;

    // The caller publishes all writes via image transitions or the compiled buffer plan.
    enum class ComputeSync { Global, ImageTransition, SampleNextMip, BufferGraph, IndirectInstances };

    struct StorageRange
    {
        VkDeviceSize offset, bytes;
        PassInspector::Access access;
    };

    struct Inputs
    {
        Buffer* vertices{};
        Buffer* instances{};
        Buffer* extra{};
        Buffer* auxiliary{};
        Buffer* camera{};
        uint32_t compareMask{};
        uint32_t materialMask{}; // Material maps eligible for filtering, excluding depth and lighting inputs.
        std::array<Texture*, 6> textures{};
        Texture* cube{};
        Texture* output{};
        uint32_t outputLevel{};
        std::array<Texture*, 4> table{};
        Texture* localDepth{}; // glTF receiver, set 0 binding 15
        std::array<Texture*, 2> groundMaps{}; // Splat and detail, bindings 16 and 17
        DynamicUniformSlice constants{};
        // Optional single-level view for the first sampled image (binding 5).
        uint32_t inputMip = VK_REMAINING_MIP_LEVELS;
        // Descriptor type alone cannot distinguish readonly from writeonly storage buffers.
        std::array<PassInspector::Access, 4> storageAccess{};
        ComputeSync sync = ComputeSync::Global;
        // Optional per-range inspector metadata for one storage binding. The views
        // describe shader accesses, not a change to the descriptor itself.
        uint32_t rangeBinding{};
        std::span<const StorageRange> storageRanges{};

        // Indices in DescriptorKey::images, starting at set 0 binding 5.
        Texture* image(uint32_t index) const
        {
            if (index < textures.size())
                return textures[index];
            if (index == 6)
                return cube;
            if (index == 7)
                return output;
            if (index == 12)
                return localDepth;
            if (index >= 13)
                return groundMaps[index - 13];
            return table[index - 8];
        }

        uint32_t mip(uint32_t index) const
        {
            if (index == 0)
                return inputMip;
            if (index == 7 && output && output->levels > 1)
                return outputLevel;
            return VK_REMAINING_MIP_LEVELS;
        }
    };

    class Renderer : public VulkanSampleApp
    {
      public:
        explicit Renderer(AppConfig config) : VulkanSampleApp(config, Swapchain::MAX_FRAMES_IN_FLIGHT) {}

      protected:
        VkCommandBuffer cmd{};
        Scene scene;
        VkExtent2D extent{};
        Texture screen;
        std::deque<Texture> images;
        std::deque<Buffer> buffers, targetBuffers;
        Result<Buffer*> targetBuffer(size_t bytes, std::source_location origin = std::source_location::current())
        {
            auto& item = targetBuffers.emplace_back();
            EX_TRY(item.init(_vk, bytes,
                             VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | addressUsage(), nullptr,
                             BufferMemory::HostCoherent, origin));
            return &item;
        }
        VkPipelineLayout layout{};
        VkDescriptorSetLayout bindings{};
        std::vector<VkDescriptorPool> descriptorPools;
        DescriptorCache descriptorCache;
        std::unique_ptr<DescriptorHeaps> heaps;
        bool cacheHeapDescriptors{}, preferLocalHeaps{};

        TextureTable textureTable;
        std::deque<DynamicUniformBuffer> drawUniforms;
        std::vector<std::pair<Buffer*, Buffer*>> frameBuffers;
        bool firstDispatch{};
        BarrierMode imageBarriers = BarrierMode::Synchronization2;
        bool batchBarriers{};
        bool localShadowBinding{};
        uint32_t maxDraws = 512;
        VkDeviceSize uniformBytesPerDraw = 256;
        VkSampler sampler{}, repeatSampler{}, panoramaSampler{}, compareSampler{}, nearestSampler{},
            nearestRepeatSampler{}, anisotropicSampler{};
        float materialAnisotropy = 1.f;

        VkSampler materialSampler() const
        {
            return anisotropicSampler ? anisotropicSampler : repeatSampler;
        }

        Buffer* uniforms{};
        Program pass;
        VkClearColorValue background{{.025f, .04f, .075f, 1}};

        VkBufferUsageFlags addressUsage() const
        {
            return heaps ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT : 0;
        }

        Result<DynamicUniformSlice> writeUniforms(const void* data, size_t bytes)
        {
            auto& buffer = drawUniforms[_frameIndex];
            if (!buffer.initialized())
            {
                const auto& props = _vk.properties;
                // Keep the existing lesson budget, including the direct instancing stress tests.
                const auto alignment = props.limits.minUniformBufferOffsetAlignment;
                const auto stride = (uniformBytesPerDraw + alignment - 1) / alignment * alignment;
                const auto capacity = std::max<VkDeviceSize>(1024 * 1024, stride * maxDraws);
                EX_TRY(buffer.init(_vk, capacity, heaps != nullptr));
            }
            return buffer.write(data, bytes);
        }

        Result<Buffer*> storage(size_t bytes, const void* initial = nullptr,
                                std::source_location origin = std::source_location::current())
        {
            constexpr auto usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                                   VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                                   VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                                   VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
            auto& item = buffers.emplace_back();
            EX_TRY(item.init(_vk, bytes, usage | addressUsage(), initial,
                             BufferMemory::HostCoherent, origin));
            return &item;
        }

        // Mesh and material bindings store stable Buffer pointers. Rotate only the backing handles,
        // once per submitted frame, so the CPU never overwrites a previous frame's data.
        Result<Buffer*> frameStorage(size_t bytes, std::source_location origin = std::source_location::current())
        {
            static_assert(Swapchain::MAX_FRAMES_IN_FLIGHT == 2);
            Buffer* current{};
            EX_ASSIGN(current, storage(bytes, nullptr, origin));
            if (frameCount() > 1)
            {
                Buffer* next{};
                EX_ASSIGN(next, storage(bytes, nullptr, origin));
                frameBuffers.emplace_back(current, next);
            }
            return current;
        }

        Result<Texture*> texture(VkExtent2D size, VkFormat format = hdr, uint32_t layers = 1,
                                 VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT, uint32_t levels = 1,
                                 std::source_location origin = std::source_location::current())
        {
            auto& item = images.emplace_back();
            EX_TRY(item.init(_vk, size, format, layers, samples, levels,
                             imageBarriers, 0, origin));
            return &item;
        }

        // Resolve logical slots after acquiring this frame's buffers. No Vulkan handles
        // or command-buffer state are retained by a cached plan.
        template<class Step, size_t N>
        Status recordBufferBarriers(const Step& step, const std::array<Buffer*, N>& slots)
        {
            for (const auto& use : step.pass.buffers)
                if (use.slot >= N || !slots[use.slot] || !use.range.fits(slots[use.slot]->size()))
                    return fail(ErrorKind::InvalidState, "Missing or undersized render graph buffer");
            for (const auto& edge : step.bufferBefore)
                if (!edge.range.fits(slots[edge.slot]->size()))
                    return fail(ErrorKind::InvalidState, "Invalid graph barrier range");

            std::array<VkBufferMemoryBarrier2, N> barriers{};
            VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            info.pBufferMemoryBarriers = barriers.data();
            const auto flush = [&]()
            {
                ResourceEvents::barriers2(cmd, info);
                vkCmdPipelineBarrier2(cmd, &info);
                info.bufferMemoryBarrierCount = 0;
            };
            for (const auto& edge : step.bufferBefore)
            {
                if (info.bufferMemoryBarrierCount == barriers.size())
                    flush();
                auto& b = barriers[info.bufferMemoryBarrierCount++];
                b.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
                b.srcStageMask = edge.src.stages;
                b.srcAccessMask = edge.src.access;
                b.dstStageMask = edge.dst.stages;
                b.dstAccessMask = edge.dst.access;
                b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
                b.buffer = slots[edge.slot]->handle();
                b.offset = edge.range.offset;
                b.size = edge.range.bytes;
                if (!batchBarriers)
                    flush();
            }
            if (info.bufferMemoryBarrierCount)
                flush();
            return {};
        }

        template<class Resolve>
        Status recordImageBarriers(std::span<GraphImageLayouts::Barrier> barriers, Resolve resolve)
        {
            if (barriers.empty())
                return {};
            Texture::Batch batch(cmd, batchBarriers);
            for (auto& b : barriers)
            {
                auto* image = resolve(b.slot);
                if (!image || (b.preserve && image->layout == VK_IMAGE_LAYOUT_UNDEFINED))
                    return fail(ErrorKind::InvalidState, "Unbound or undefined frame graph image " + std::to_string(b.slot));
                b.previous = image->layout;
                if (b.publishMip != VK_REMAINING_MIP_LEVELS)
                {
                    if (image->layout != VK_IMAGE_LAYOUT_GENERAL || b.publishMip + 1 >= image->levels)
                        return fail(ErrorKind::InvalidState, "Invalid frame graph mip dependency");
                    batch.publishMip(image, b.publishMip);
                }
                else if (b.required(image->layout))
                    batch.add(image, b.layout);
            }
            return {};
        }

        void sample(Texture* t)
        {
            t->transition(cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }

        void sampleTogether(std::initializer_list<Texture*> targets,
                            std::source_location origin = std::source_location::current())
        {
            Texture::Batch batch(cmd, batchBarriers, origin);
            for (auto* target : targets)
                batch.add(target, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }

        void begin(std::initializer_list<Texture*> colors, Texture* depth = nullptr, bool load = false,
                   Texture* resolve = nullptr, int face = 0, bool preserveDepth = false,
                   std::span<Texture* const> sampleBefore = {}, bool singleFace = false)
        {
            ++_stats.passes;
            beginRendering(colors, depth, load, resolve, face, preserveDepth, {}, sampleBefore, singleFace);
        }

        // The frame graph has already prepared these attachments outside rendering.
        void beginPrepared(std::initializer_list<Texture*> colors, Texture* depth, bool load)
        {
            ++_stats.passes;
            beginRendering(colors, depth, load, nullptr, 0, false, {}, {}, false, true);
        }

        void beginTargets(std::span<Texture* const> colors, Texture* depth, bool load)
        {
            ++_stats.passes;
            beginRendering(colors, depth, load);
        }

        void beginRendering(std::span<Texture* const> colors, Texture* depth, bool load,
                            Texture* resolve = nullptr, int face = 0, bool preserveDepth = false,
                            std::string_view label = {}, std::span<Texture* const> sampleBefore = {},
                            bool singleFace = false, bool prepared = false)
        {
            if (_passes.recording())
            {
                _passes.begin(cmd, _stats.drawCalls, label);
                for (auto* color : colors)
                {
                    if (color == &screen)
                        _passes.backbuffer(load);
                    else
                    {
                        const auto layer = color->layers == 6 ? unsigned(face) : 0u;
                        _passes.image(color, PassInspector::Access::Target, 0, layer);
                        if (load)
                            _passes.image(color, PassInspector::Access::Input, 0, layer);
                    }
                }
                _passes.image(resolve, PassInspector::Access::Target, 0, 0, -1, true);
                _passes.image(depth, PassInspector::Access::Target);
                if (load || preserveDepth)
                    _passes.image(depth, PassInspector::Access::Input);
            }
            pass = {};
            auto target = colors.size() ? *colors.begin() : depth;
            auto size = target->extent;
            pass.samples = target->samples;
            VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
            info.renderArea.extent = size;
            info.layerCount = colors.size() ? 1u : depth->layers;
            if (!prepared)
            {
                Texture::Batch batch(cmd, batchBarriers);
                for (auto* input : sampleBefore)
                    batch.add(input, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                for (auto* t : colors)
                {
                    if (singleFace)
                        batch.addFace(t, uint32_t(face));
                    else
                        batch.add(t, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                }
                if (resolve)
                    batch.add(resolve, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                if (depth)
                    batch.add(depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
            }

            VkRenderingAttachmentInfo color[ResourceEvents::maxColors]{};
            for (auto t : colors)
            {
                pass.formats[info.colorAttachmentCount] = t->format;
                auto& out = color[info.colorAttachmentCount++];
                out.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
                out.imageView = t->layers == 6 ? t->faces[face] : t->view;
                out.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                out.loadOp = load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
                out.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                if (colors.size() == 1)
                    out.clearValue.color = background;
            }
            if (resolve)
            {
                color[0].resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
                color[0].resolveImageView = resolve->view;
                color[0].resolveImageLayout = resolve->layout;
            }
            info.pColorAttachments = color;
            VkRenderingAttachmentInfo z{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            if (depth)
            {
                pass.depth = depth->format;
                z.imageView = depth->view;
                z.imageLayout = depth->layout;
                z.loadOp = (load || preserveDepth) ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
                z.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                z.clearValue.depthStencil = {1, 0};
                info.pDepthAttachment = &z;
                if (depth->format == depthFormat)
                    info.pStencilAttachment = &z;
            }
            unsigned slot = 0;
            for (auto* colorTarget : colors)
                ResourceEvents::attachment(cmd, slot++, colorTarget->handle(), load,
                                           colorTarget->layers == 6 ? unsigned(face) : 0u, 1,
                                           resolve ? resolve->handle() : VK_NULL_HANDLE);
            if (depth)
                ResourceEvents::attachment(cmd, ResourceEvents::depthSlot, depth->handle(),
                                           load || preserveDepth, 0, info.layerCount);
            vkCmdBeginRendering(cmd, &info);
            VkViewport vp{0, 0, float(size.width), float(size.height), 0, 1};
            vkCmdSetViewport(cmd, 0, 1, &vp);
            vkCmdSetScissor(cmd, 0, 1, &info.renderArea);
        }

        void end()
        {
            vkCmdEndRendering(cmd);
            ResourceEvents::endRendering(cmd);
            _passes.end(cmd, _stats.drawCalls);
        }

        Pipelines::Target pipelineTarget(const TextureTable* table, VkPipelineBindPoint point) const
        {
            Pipelines::Target target;
            target.layout = table ? table->layout : layout;
            target.extra = table ? &table->description : nullptr;
            target.mapping = heaps ? heaps->mapping(point) : nullptr;
            return target;
        }

        Result<VkPipeline> graphics(Program p)
        {
            if (_passes.active())
            {
                _passes.shader(p.fragment);
                _passes.shader(p.vertex);
                _passes.shader(p.geometry);
                _passes.shader(p.patch);
                _passes.shader(p.task);
            }
            p.formats = pass.formats;
            p.depth = pass.depth;
            p.samples = pass.samples;
            const auto target = pipelineTarget(p.usesTextureTable ? &textureTable : nullptr,
                                               VK_PIPELINE_BIND_POINT_GRAPHICS);
            const VkPipeline* pipeline{};
            EX_ASSIGN(pipeline, _pipelines.graphics(std::move(p), target));
            return *pipeline;
        }

#include "Commands.inl"
#include "DebugDraw.inl"
#include "Frame.inl"
    };
} // namespace Eugenix::Vulkan::Tutorial

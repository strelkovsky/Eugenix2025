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
#include "Render/Vulkan/ShaderModule.h"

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

    enum class Blend
    {
        Opaque,
        Alpha,
        AlphaAdd,
        Add,
        Weighted,
        Premultiplied
    };
    enum class Stencil
    {
        None,
        Mark,
        Outline,
        Volume,
        Inside
    };

    struct VertexLayout
    {
        struct Attribute
        {
            uint32_t location, components, offset, binding;
            VkFormat format = VK_FORMAT_UNDEFINED;
            auto operator<=>(const Attribute&) const = default;
        };
        std::array<uint32_t, 4> strides{};
        std::array<bool, 4> instanced{};
        std::vector<Attribute> attributes;
        auto operator<=>(const VertexLayout&) const = default;
    };

    struct Program
    {
        std::string vertex = "mesh.vert", fragment = "lit.frag", geometry, patch;
        VkPrimitiveTopology topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        Blend blend{};
        Stencil stencil{};
        VkCullModeFlags cull{};
        bool depthWrite = true, wire = false;
        std::array<VkFormat, ResourceEvents::maxColors> formats{};
        VkFormat depth{};
        VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
        VertexLayout vertexLayout;
        bool useDepth = true, clockwise = false;
        VkCompareOp compare = VK_COMPARE_OP_LESS;
        uint32_t patchVertices = 3;
        float lineWidth = 1;
        bool bias{};
        bool usesTextureTable{};
        bool meshShader{};
        std::string task;
        // Part of the pipeline key, including when rebuilding a shader after F5.
        uint32_t meshGroupSize{}, taskGroupSize{}, taskEntryWords{2};

        VkPrimitiveTopology inputTopology() const
        {
            return patch.empty() ? topology : VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
        }

        auto operator<=>(const Program&) const = default;
    };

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
            EX_TRY(item.init(_device, _deviceMemoryProperties, bytes,
                             VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | addressUsage(), nullptr,
                             BufferMemory::HostCoherent, origin));
            return &item;
        }
        std::map<Program, VkPipeline> pipelines;
        std::map<std::string, VkPipeline> kernels;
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
                VkPhysicalDeviceProperties props{};
                vkGetPhysicalDeviceProperties(_physicalDevice, &props);
                // Keep the existing lesson budget, including the direct instancing stress tests.
                const auto alignment = props.limits.minUniformBufferOffsetAlignment;
                const auto stride = (uniformBytesPerDraw + alignment - 1) / alignment * alignment;
                const auto capacity = std::max<VkDeviceSize>(1024 * 1024, stride * maxDraws);
                EX_TRY(buffer.init(_device, _deviceMemoryProperties, props.limits, capacity, heaps != nullptr));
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
            EX_TRY(item.init(_device, _deviceMemoryProperties, bytes, usage | addressUsage(), initial,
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
            EX_TRY(item.init(_device, _deviceMemoryProperties, size, format, layers, samples, levels,
                             imageBarriers, 0, origin));
            return &item;
        }

        // Resolve logical slots after acquiring this frame's buffers. No Vulkan handles
        // or command-buffer state are retained by a cached plan.
        template<class Step, size_t N>
        Result<> recordBufferBarriers(const Step& step, const std::array<Buffer*, N>& slots)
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
        Result<> recordImageBarriers(std::span<GraphImageLayouts::Barrier> barriers, Resolve resolve)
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

        static bool affected(const Program& p, const std::set<std::string>& changed)
        {
            return changed.contains(p.vertex) || changed.contains(p.fragment) ||
                   changed.contains(p.task) || changed.contains(p.geometry) ||
                   (!p.patch.empty() && (changed.contains(p.patch + ".tesc") || changed.contains(p.patch + ".tese")));
        }

        virtual const TextureTable* computeTable(const std::string&) const { return nullptr; }
        virtual void shadersReloaded(const std::set<std::string>&, const PipelineStats&) {}

        Result<size_t> applyShaders(const fs::path& directory, const std::set<std::string>& changed) final
        {
            if (changed.empty())
                return 0;

            const auto before = _pipelineCache.stats();
            // Stage replacements before touching a live handle. On failure release the
            // candidates, on success release the old handles after both fences signal.
            struct Replacements
            {
                PipelineCache& cache;
                std::vector<std::pair<VkPipeline*, VkPipeline>> items;

                ~Replacements()
                {
                    for (auto& item : items)
                        cache.release(item.second);
                }
            } pending{_pipelineCache, {}};
            for (auto& [program, pipeline] : pipelines)
            {
                if (pipeline && affected(program, changed))
                {
                    auto& item = pending.items.emplace_back(&pipeline, VK_NULL_HANDLE);
                    EX_ASSIGN(item.second, createGraphics(program, directory));
                }
            }
            for (auto& [name, pipeline] : kernels)
            {
                if (pipeline && changed.contains(name))
                {
                    auto& item = pending.items.emplace_back(&pipeline, VK_NULL_HANDLE);
                    EX_ASSIGN(item.second, createCompute(name, computeTable(name), directory));
                }
            }
            EX_TRY(waitForFrames());
            for (auto& [live, replacement] : pending.items)
                std::swap(*live, replacement);
            shadersReloaded(changed, before);
            return pending.items.size();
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
            auto& result = pipelines[p];
            if (result)
                return result;
            EX_ASSIGN(result, createGraphics(p, _reload.directory()));
            return result;
        }

        Result<VkPipeline> createGraphics(const Program& p, const fs::path& directory)
        {
            std::vector<VkPipelineShaderStageCreateInfo> stages;
            stages.reserve(5);
            std::vector<std::string> names;
            std::deque<ShaderModule> modules;
            auto add = [&](VkShaderStageFlagBits type, const std::string& name) -> Result<>
            {
                VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
                stage.stage = type;
                stage.pName = "main";
                auto& module = modules.emplace_back();
                EX_TRY(module.load(_device, nullptr, _reload.shaderPath(name, directory)));
                stage.module = module.Get();
                stages.push_back(stage);
                if (_pipelineCache.catalog.enabled)
                    names.push_back(name);
                return {};
            };
            // ID 0 is the local width. Mesh consumes the task width via ID 1.
            // Both stages use ID 2 for the number of words in each task payload entry.
            constexpr VkSpecializationMapEntry meshMap[] = {
                {0, 0, sizeof(uint32_t)},
                {1, sizeof(uint32_t), sizeof(uint32_t)},
                {2, 2 * sizeof(uint32_t), sizeof(uint32_t)}
            };
            constexpr VkSpecializationMapEntry taskMap[] = {
                {0, sizeof(uint32_t), sizeof(uint32_t)},
                {2, 2 * sizeof(uint32_t), sizeof(uint32_t)}
            };
            const uint32_t values[] = {p.meshGroupSize, p.taskGroupSize, p.taskEntryWords};
            const VkSpecializationInfo taskInfo{2, taskMap, sizeof(values), values};
            const uint32_t meshEntries = p.task.empty() || !p.taskGroupSize ? 1u : 3u;
            const VkSpecializationInfo meshInfo{meshEntries, meshMap, sizeof(values), values};

            if (!p.task.empty())
            {
                EX_TRY(add(VK_SHADER_STAGE_TASK_BIT_EXT, p.task));
                if (p.taskGroupSize)
                    stages.back().pSpecializationInfo = &taskInfo;
            }
            EX_TRY(add(p.meshShader ? VK_SHADER_STAGE_MESH_BIT_EXT : VK_SHADER_STAGE_VERTEX_BIT, p.vertex));
            if (p.meshShader && p.meshGroupSize)
                stages.back().pSpecializationInfo = &meshInfo;
            if (!p.patch.empty())
            {
                EX_TRY(add(VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, p.patch + ".tesc"));
                EX_TRY(add(VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, p.patch + ".tese"));
            }
            if (!p.geometry.empty())
                EX_TRY(add(VK_SHADER_STAGE_GEOMETRY_BIT, p.geometry));
            EX_TRY(add(VK_SHADER_STAGE_FRAGMENT_BIT, p.fragment));
            VkPipelineVertexInputStateCreateInfo vi{
                VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
            std::vector<VkVertexInputAttributeDescription> layoutAttributes;
            std::vector<VkVertexInputBindingDescription> layoutBindings;
            if (!p.vertexLayout.attributes.empty())
            {
                constexpr VkFormat formats[] = {VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT,
                                                VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT};
                for (auto a : p.vertexLayout.attributes)
                {
                    if (a.format == VK_FORMAT_UNDEFINED && (a.components == 0 || a.components > 4))
                        return fail(ErrorKind::InvalidState, "Invalid vertex attribute format");
                    const auto format = a.format != VK_FORMAT_UNDEFINED ? a.format : formats[a.components - 1];
                    layoutAttributes.push_back({a.location, a.binding, format, a.offset});
                }
                for (uint32_t i = 0; i < p.vertexLayout.strides.size(); ++i)
                    if (auto stride = p.vertexLayout.strides[i])
                        layoutBindings.push_back({i, stride,
                                                  p.vertexLayout.instanced[i] ? VK_VERTEX_INPUT_RATE_INSTANCE
                                                                              : VK_VERTEX_INPUT_RATE_VERTEX});
                vi.vertexBindingDescriptionCount = uint32_t(layoutBindings.size());
                vi.pVertexBindingDescriptions = layoutBindings.data();
                vi.vertexAttributeDescriptionCount = uint32_t(layoutAttributes.size());
                vi.pVertexAttributeDescriptions = layoutAttributes.data();
            }
            VkPipelineInputAssemblyStateCreateInfo ia{
                VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
            ia.topology = p.inputTopology();
            VkPipelineTessellationStateCreateInfo tess{
                VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO};
            tess.patchControlPoints = p.patchVertices;
            VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
            vp.viewportCount = vp.scissorCount = 1;
            VkPipelineRasterizationStateCreateInfo raster{
                VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
            raster.depthClampEnable = p.stencil == Stencil::Volume || p.stencil == Stencil::Inside;
            raster.lineWidth = p.lineWidth;
            raster.depthBiasEnable = p.bias;
            raster.depthBiasConstantFactor = raster.depthBiasSlopeFactor = 1.f;
            raster.frontFace = p.clockwise ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
            raster.polygonMode = p.wire ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
            raster.cullMode = p.cull;
            VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
            ms.rasterizationSamples = p.samples;
            VkPipelineDepthStencilStateCreateInfo ds{
                VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
            ds.depthTestEnable = p.useDepth && p.depth != VK_FORMAT_UNDEFINED &&
                                 p.stencil != Stencil::Inside && p.stencil != Stencil::Outline;
            ds.depthWriteEnable = ds.depthTestEnable && p.depthWrite;
            ds.depthCompareOp = p.wire ? VK_COMPARE_OP_LESS_OR_EQUAL : p.compare;
            if (p.stencil != Stencil::None)
            {
                ds.stencilTestEnable = true;
                ds.front.compareMask = ds.front.writeMask = 255;
                ds.front.reference = p.stencil == Stencil::Inside ? 0 : 1;
                ds.front.compareOp = (p.stencil == Stencil::Outline || p.stencil == Stencil::Inside)
                                         ? VK_COMPARE_OP_NOT_EQUAL
                                         : VK_COMPARE_OP_ALWAYS;
                if (p.stencil == Stencil::Mark)
                    ds.front.passOp = VK_STENCIL_OP_REPLACE;
                ds.back = ds.front;
                if (p.stencil == Stencil::Volume)
                {
                    ds.front.depthFailOp = VK_STENCIL_OP_DECREMENT_AND_WRAP;
                    ds.back.depthFailOp = VK_STENCIL_OP_INCREMENT_AND_WRAP;
                }
            }
            VkPipelineColorBlendAttachmentState blends[ResourceEvents::maxColors]{};
            uint32_t count = 0;
            for (auto f : p.formats)
                if (f != VK_FORMAT_UNDEFINED)
                {
                    auto& b = blends[count++];
                    b.colorWriteMask = p.stencil == Stencil::Volume ? 0 : 15;
                    b.blendEnable = p.blend != Blend::Opaque;
                    b.srcColorBlendFactor = b.srcAlphaBlendFactor =
                        (p.blend == Blend::Alpha || p.blend == Blend::AlphaAdd) ? VK_BLEND_FACTOR_SRC_ALPHA
                                                                                : VK_BLEND_FACTOR_ONE;
                    b.dstColorBlendFactor = b.dstAlphaBlendFactor =
                        (p.blend == Blend::Alpha || p.blend == Blend::Premultiplied)
                            ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE;
                    if (p.blend == Blend::Weighted && count == 2)
                    {
                        b.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
                        b.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
                    }
                }
            VkPipelineColorBlendStateCreateInfo blend{
                VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
            blend.attachmentCount = count;
            blend.pAttachments = blends;
            VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
            VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
            dyn.dynamicStateCount = 2;
            dyn.pDynamicStates = states;
            VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
            rendering.colorAttachmentCount = count;
            rendering.pColorAttachmentFormats = p.formats.data();
            rendering.depthAttachmentFormat = p.depth;
            if (p.depth == depthFormat)
                rendering.stencilAttachmentFormat = p.depth;
            VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
            ci.pNext = &rendering;
            ci.stageCount = uint32_t(stages.size());
            ci.pStages = stages.data();
            ci.pVertexInputState = p.meshShader ? nullptr : &vi;
            ci.pInputAssemblyState = p.meshShader ? nullptr : &ia;
            ci.pTessellationState = p.meshShader ? nullptr : &tess;
            ci.pViewportState = &vp;
            ci.pRasterizationState = &raster;
            ci.pMultisampleState = &ms;
            ci.pDepthStencilState = &ds;
            ci.pColorBlendState = &blend;
            ci.pDynamicState = &dyn;
            ci.layout = p.usesTextureTable ? textureTable.layout : layout;
            VkPipelineCreateFlags2CreateInfoKHR flags{VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR};
            if (heaps)
                heaps->configure(flags, ci, stages);
            VkPipeline pipeline{};
            const auto* extra = p.usesTextureTable ? &textureTable.description : nullptr;
            EX_ASSIGN(pipeline, _pipelineCache.create(ci, names, extra));
            if (_debug.namesEnabled())
                _debug.name(VK_OBJECT_TYPE_PIPELINE, pipeline, (p.vertex + " + " + p.fragment).c_str());
            return pipeline;
        }

#include "Commands.inl"
#include "DebugDraw.inl"
#include "Frame.inl"
    };
} // namespace Eugenix::Vulkan::Tutorial

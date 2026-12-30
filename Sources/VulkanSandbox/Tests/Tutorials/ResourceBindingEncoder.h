#pragma once

#include "../RenderStats.h"
#include "PassBindings.h"
#include "Render/Vulkan/DescriptorHeaps.h"
#include "Render/Vulkan/TextureTable.h"

namespace Eugenix::Vulkan::Tutorial
{
    // A view of the current recording. The renderer owns the pools, heap rows and rotating buffers.
    template <class Inspector> struct ResourceBindingEncoder
    {
        VkCommandBuffer cmd;
        DrawBindings& sets;
        DescriptorHeaps* heaps;
        const TextureSamplers& samplers;
        const TextureTable& materials;
        const Buffer& scene;
        RenderStats& stats;
        Inspector& passes;

        [[nodiscard]] Status begin(uint32_t slot) const
        {
            if (!heaps)
                return sets.begin(slot);
            heaps->begin(cmd, slot);
            return {};
        }

        [[nodiscard]] Status submit(VkPipelineBindPoint point, const Inputs& in,
                                    const TextureTable* table = nullptr) const
        {
            if (point != VK_PIPELINE_BIND_POINT_GRAPHICS && point != VK_PIPELINE_BIND_POINT_COMPUTE)
                return fail(ErrorKind::InvalidState, "Unsupported resource bind point");
            if (!heaps && table && (!table->layout || table->level >= table->filters.size() ||
                                     !table->filters[table->level].set))
                return fail(ErrorKind::InvalidState, "Missing texture table descriptor set");

            DescriptorKey key;
            key.buffers[0] = in.constants.descriptor.buffer ? in.constants.descriptor : scene.descriptor();
            const auto offset = in.constants.dynamicOffset;
            const Buffer* storage[] = {in.vertices, in.instances, in.extra, in.auxiliary};
            for (uint32_t i = 0; i < std::size(storage); ++i)
                if (storage[i])
                    key.buffers[i + 1] = storage[i]->descriptor();
            if (in.camera)
                key.buffers[5] = in.camera->descriptor();

            uint32_t sampled{};
            EX_TRY(encodeImages(in, key, sampled));
            if (heaps)
            {
                // Set 1 is already resident in the heap. Only the per-draw row changes.
                EX_TRY(heaps->bind(cmd, key, offset, [&](uint32_t i)
                {
                    return in.image(i)->viewDescription(in.mip(i));
                }));
            }
            else
                EX_TRY(submitSets(point, key, offset, sampled, table));

            // Record logical accesses even when the previous command already bound this set.
            if (passes.active())
                trace(in, key, offset);
            return {};
        }

        template <class T> void push(const T& values) const
        {
            static_assert(sizeof(T) % 4 == 0);
            if (heaps)
                heaps->push(cmd, 0, &values, sizeof(values));
            else
                vkCmdPushConstants(cmd, sets.layout(), VK_SHADER_STAGE_ALL, 0, sizeof(values), &values);
        }

      private:
        VkSampler filter(const Inputs& in, uint32_t index, const Texture& texture) const
        {
            const auto mask = 1u << index;
            VkSampler material{};
            if (in.materialMask & mask)
            {
                if (materials.level > 0)
                    material = materials.materialFilter(texture.repeat);
                else if (texture.repeat)
                    material = samplers[TextureSamplers::Material];
            }
            return samplers.select(texture, (in.compareMask & mask) != 0, material);
        }

        Status encodeImages(const Inputs& in, DescriptorKey& key, uint32_t& sampled) const
        {
            // Bindings 5..11 are sampled, 12 is a storage image without a sampler.
            for (uint32_t i = 0; i < 8; ++i)
            {
                const auto* texture = in.image(i);
                if (!texture)
                    continue;
                VkSampler sampler{};
                if (i != 7)
                {
                    sampler = filter(in, i, *texture);
                    ++sampled;
                }
                EX_ASSIGN(key.images[i], texture->descriptor(sampler, in.mip(i)));
            }

            for (uint32_t i = 0; i < in.table.size(); ++i)
            {
                if (bool(in.table[i]) != bool(in.table[0]))
                    return fail(ErrorKind::InvalidState, "Incomplete descriptor image table");
                if (in.table[i])
                {
                    EX_ASSIGN(key.images[8 + i], in.table[i]->descriptor(samplers[TextureSamplers::Clamp]));
                    ++sampled;
                }
            }

            if (heaps && (in.localDepth || in.groundMaps[0] || in.groundMaps[1]))
                return fail(ErrorKind::InvalidState, "Extended glTF bindings require descriptor sets");
            if (in.localDepth)
            {
                EX_ASSIGN(key.images[12], in.localDepth->descriptor(samplers[TextureSamplers::Nearest]));
                ++sampled;
            }
            if (in.groundMaps[0] || in.groundMaps[1])
            {
                if (!in.groundMaps[0] || !in.groundMaps[1])
                    return fail(ErrorKind::InvalidState, "glTF terrain requires both map bindings");
                EX_ASSIGN(key.images[13], in.groundMaps[0]->descriptor(samplers[TextureSamplers::Clamp]));
                EX_ASSIGN(key.images[14], in.groundMaps[1]->descriptor(samplers[TextureSamplers::Material]));
                sampled += 2;
            }
            return {};
        }

        Status submitSets(VkPipelineBindPoint point, const DescriptorKey& key, uint32_t offset,
                          uint32_t sampled, const TextureTable* table) const
        {
            DrawBindings::Update update;
            EX_ASSIGN(update, sets.bind(cmd, point, key, offset, stats.descriptorCacheEnabled));
            if (update.hit)
                ++stats.setHits;
            else
            {
                ++stats.setAllocations;
                ++stats.setUpdates;
            }
            if (update.bound)
                stats.bindSet(sampled, key.buffers[5].buffer ? 2 : 1);
            else
                ++stats.skippedSetBinds;
            if (table)
            {
                table->bind(cmd, point);
                stats.bindSet(table->size, 0);
            }
            return {};
        }

        void trace(const Inputs& in, const DescriptorKey& key, uint32_t offset) const
        {
            using Access = DrawTrace::Access;
            const auto& constants = key.buffers[0];
            passes.buffer(constants.buffer, Access::Input, 0, constants.offset + offset);
            if (const auto& camera = key.buffers[5]; camera.buffer)
                passes.buffer(camera.buffer, Access::Input, 14, camera.offset);
            for (uint32_t i = 0; i < in.storageAccess.size(); ++i)
            {
                const auto& storage = key.buffers[i + 1];
                if (!storage.buffer)
                    continue;
                if (in.rangeBinding != i + 1 || in.storageRanges.empty())
                    passes.buffer(storage.buffer, in.storageAccess[i], int(i + 1), storage.offset, storage.range);
                else
                    for (const auto& range : in.storageRanges)
                    {
                        // A whole tail stops at the descriptor end, even in a larger shared allocation.
                        if (range.offset >= storage.range)
                            continue;
                        const auto bytes = std::min(range.bytes, storage.range - range.offset);
                        passes.buffer(storage.buffer, range.access, int(i + 1), storage.offset + range.offset, bytes);
                    }
            }
            for (uint32_t i = 0; i < std::size(key.images); ++i)
            {
                if (!key.images[i].imageView)
                    continue;
                const int binding = i < 8 ? int(i + 5) : i < 12 ? 13 : int(i + 3);
                const uint32_t element = binding == 13 ? i - 8 : 0;
                passes.image(in.image(i), i == 7 ? Access::Target : Access::Input, in.mip(i), 0,
                             binding, false, element);
            }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial

Status createBindings()
{
    std::array<VkSamplerCreateInfo, DescriptorHeaps::samplerCount> filters{};
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.maxLod = VK_LOD_CLAMP_NONE;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    filters[0] = si;
    EX_TRY(checkResult(vkCreateSampler(_vk.device, &si, nullptr, &sampler), "vkCreateSampler"));
    si.addressModeU = si.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    filters[1] = si;
    auto& material = filters[DescriptorHeaps::materialSlot];
    material = si;
    if (_vk.enabled.enableSamplerAnisotropy && materialAnisotropy > 1.f)
    {
        const auto& props = _vk.properties;
        materialAnisotropy = std::min(materialAnisotropy, props.limits.maxSamplerAnisotropy);
        material.anisotropyEnable = VK_TRUE;
        material.maxAnisotropy = materialAnisotropy;
        EX_TRY(checkResult(vkCreateSampler(_vk.device, &material, nullptr, &anisotropicSampler),
                           "vkCreateSampler (material)"));
    }
    else
        materialAnisotropy = 1.f;
    EX_TRY(checkResult(vkCreateSampler(_vk.device, &si, nullptr, &repeatSampler), "vkCreateSampler"));
    si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    filters[2] = si;
    EX_TRY(checkResult(vkCreateSampler(_vk.device, &si, nullptr, &panoramaSampler), "vkCreateSampler"));
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    filters[3] = si;
    EX_TRY(checkResult(vkCreateSampler(_vk.device, &si, nullptr, &nearestSampler), "vkCreateSampler"));
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    filters[4] = si;
    EX_TRY(checkResult(vkCreateSampler(_vk.device, &si, nullptr, &nearestRepeatSampler), "vkCreateSampler"));
    si.compareEnable = true;
    si.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    si.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    filters[5] = si;
    EX_TRY(checkResult(vkCreateSampler(_vk.device, &si, nullptr, &compareSampler), "vkCreateSampler"));
    if (_vk.enabled.descriptorHeap)
    {
        heaps = std::make_unique<DescriptorHeaps>();
        auto status = heaps->init(_vk.device, _vk.physicalDevice, _vk.memory, frameCount(), maxDraws,
                                  sizeof(Push), cacheHeapDescriptors, preferLocalHeaps,
                                  {sampler, repeatSampler, panoramaSampler, nearestSampler,
                                   nearestRepeatSampler, compareSampler, materialSampler()}, filters);
        if (!status)
        {
            if (status.error().result == VK_ERROR_DEVICE_LOST)
                return status;
            std::printf("Descriptor heaps unavailable (%s), using sets\n", status.error().message.c_str());
            heaps.reset();
        }
    }
    if (!heaps)
        EX_TRY(drawBindings.init(_vk, frameCount(), maxDraws, sizeof(Push), localShadowBinding,
                                 _pipelineCache.catalog.base));
    EX_ASSIGN(uniforms, frameStorage(sizeof(Scene)));
    return {};
}

Status bind(const Inputs& in, VkPipelineBindPoint point = VK_PIPELINE_BIND_POINT_GRAPHICS)
{
    DescriptorKey key;
    key.buffers[0] = in.constants.descriptor.buffer ? in.constants.descriptor : uniforms->descriptor();
    const uint32_t offset = in.constants.dynamicOffset;
    Buffer* sources[] = {in.vertices, in.instances, in.extra, in.auxiliary};
    for (uint32_t i = 0; i < 4; ++i)
        if (sources[i])
            key.buffers[i + 1] = sources[i]->descriptor();
    if (in.camera)
        key.buffers[5] = in.camera->descriptor();

    // Capture the logical bindings even on descriptor-cache hits and descriptor heap paths.
    if (_passes.active())
    {
        _passes.buffer(key.buffers[0].buffer, PassInspector::Access::Input, 0, key.buffers[0].offset + offset);
        _passes.buffer(key.buffers[5].buffer, PassInspector::Access::Input, 14, key.buffers[5].offset);
        for (uint32_t i = 0; i < in.storageAccess.size(); ++i)
            if (sources[i])
            {
                if (in.rangeBinding == i + 1 && !in.storageRanges.empty())
                    for (const auto& range : in.storageRanges)
                    {
                        // A whole tail stops at the descriptor end, even in a larger shared allocation.
                        const auto bytes = range.bytes == VK_WHOLE_SIZE ? key.buffers[i + 1].range - range.offset :
                                                                         range.bytes;
                        _passes.buffer(sources[i]->handle(), range.access, int(i + 1), range.offset, bytes);
                    }
                else
                    _passes.buffer(sources[i]->handle(), in.storageAccess[i], int(i + 1), 0, key.buffers[i + 1].range);
            }
        for (uint32_t i = 0; i < 12; ++i)
            _passes.image(in.image(i), i == 7 ? PassInspector::Access::Target : PassInspector::Access::Input,
                          in.mip(i), 0, int(i + 5));
    }

    uint32_t sampledImages = 0;
    for (uint32_t i = 5; i <= 12; i++)
    {
        auto t = in.image(i - 5);
        if (!t)
            continue;
        if (i != 12)
            ++sampledImages;
        auto filter = t->repeat ? repeatSampler : sampler;
        if (in.materialMask & (1u << (i - 5)))
        {
            if (textureTable.level > 0)
                filter = textureTable.materialFilter(t->repeat);
            else if (t->repeat)
                filter = materialSampler();
        }
        if (t->panorama)
            filter = panoramaSampler;
        if (t->nearest)
            filter = t->repeat ? nearestRepeatSampler : nearestSampler;
        if (t->format == VK_FORMAT_D32_SFLOAT)
            filter = (in.compareMask & (1u << (i - 5))) ? compareSampler : nearestSampler;
        const uint32_t mip = in.mip(i - 5);
        if (mip != VK_REMAINING_MIP_LEVELS && mip >= t->mipViews.size())
            return fail(ErrorKind::InvalidState, "Invalid descriptor mip level");
        const auto view = mip == VK_REMAINING_MIP_LEVELS ? t->view : t->mipViews[mip];
        key.images[i - 5] = {i == 12 ? VK_NULL_HANDLE : filter, view, t->layout};
    }
    if (in.table[0])
    {
        for (uint32_t i = 0; i < 4; ++i)
        {
            if (!in.table[i])
                return fail(ErrorKind::InvalidState, "Incomplete descriptor image table");
            key.images[8 + i] = {sampler, in.table[i]->view, in.table[i]->layout};
        }
        sampledImages += 4;
    }

    if (in.localDepth)
    {
        if (!localShadowBinding || heaps)
            return fail(ErrorKind::InvalidState, "glTF local shadow atlas requires descriptor set binding 15");
        if (_passes.active())
            _passes.image(in.localDepth, PassInspector::Access::Input, VK_REMAINING_MIP_LEVELS, 0, 15);
        key.images[12] = {nearestSampler, in.localDepth->view, in.localDepth->layout};
        ++sampledImages;
    }

    if (in.groundMaps[0] || in.groundMaps[1])
    {
        if (!localShadowBinding || heaps || !in.groundMaps[0] || !in.groundMaps[1])
            return fail(ErrorKind::InvalidState, "glTF terrain requires both map bindings");
        for (uint32_t i = 0; i < in.groundMaps.size(); ++i)
        {
            auto* map = in.groundMaps[i];
            if (_passes.active())
                _passes.image(map, PassInspector::Access::Input, VK_REMAINING_MIP_LEVELS, 0, int(16 + i));
            key.images[13 + i] = {i == 0 ? sampler : materialSampler(), map->view, map->layout};
            ++sampledImages;
        }
    }

    if (heaps)
        return heaps->bind(cmd, key, offset, [&](uint32_t i) { return in.image(i)->viewDescription(in.mip(i)); });

    DrawBindings::Update update;
    EX_ASSIGN(update, drawBindings.bind(cmd, point, key, offset, _stats.descriptorCacheEnabled));
    if (update.hit)
        ++_stats.setHits;
    else
    {
        ++_stats.setAllocations;
        ++_stats.setUpdates;
    }
    if (update.bound)
        _stats.bindSet(sampledImages, in.camera ? 2 : 1);
    else
        ++_stats.skippedSetBinds;
    return {};
}

template <class T = Push> void push(const T& values)
{
    static_assert(sizeof(T) <= sizeof(Push) && sizeof(T) % 4 == 0);
    if (heaps)
        heaps->push(cmd, 0, &values, sizeof(values));
    else
        vkCmdPushConstants(cmd, drawBindings.layout(), VK_SHADER_STAGE_ALL, 0, sizeof(values), &values);
}

Status draw(const Program& program, const Inputs& inputs, const Push& values, uint32_t count,
              uint32_t instances = 1)
{
    VkPipeline active{};
    EX_ASSIGN(active, graphics(program));
    bindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, active);
    EX_TRY(bind(inputs));
    push(values);
    issueDraw(cmd, count, instances, 0, 0);
    _stats.draw(count, instances, program.inputTopology());
    return {};
}

void barrier(VkPipelineStageFlags2 srcStage, VkAccessFlags2 src, VkPipelineStageFlags2 dstStage,
             VkAccessFlags2 dst, std::source_location origin = std::source_location::current())
{
    VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    memory.srcStageMask = srcStage;
    memory.srcAccessMask = src;
    memory.dstStageMask = dstStage;
    memory.dstAccessMask = dst;
    VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    info.memoryBarrierCount = 1;
    info.pMemoryBarriers = &memory;
    ResourceEvents::barriers2(cmd, info, origin);
    vkCmdPipelineBarrier2(cmd, &info);
}

Status dispatch(const std::string& name, const Inputs& inputs, const Push& values, uint32_t x,
                  uint32_t y = 1, uint32_t z = 1, const TextureTable* table = nullptr)
{
    VkPipeline pipeline{};
    EX_ASSIGN(pipeline, _pipelines.compute(name, pipelineTarget(table, VK_PIPELINE_BIND_POINT_COMPUTE)));
    _passes.begin(cmd, _stats.drawCalls, name, {x, y, z});
    bindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    EX_TRY(bind(inputs, VK_PIPELINE_BIND_POINT_COMPUTE));
    if (table && !heaps)
    {
        table->bind(cmd, VK_PIPELINE_BIND_POINT_COMPUTE);
        _stats.bindSet(table->size, 0);
    }
    push(values);
    // A previous draw may still be reading persistent simulation buffers on this queue.
    if (firstDispatch)
    {
        barrier(allStages, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
        firstDispatch = false;
    }
    issueDispatch(cmd, x, y, z);
    ++_stats.dispatches;
    _passes.end(cmd, _stats.drawCalls);
    if (inputs.sync == ComputeSync::IndirectInstances)
    {
        // The optional compaction dispatch reads commands produced by culling.
        // Statistics read the coherent command buffer only after this frame's fence signals.
        barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT |
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
                VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT |
                    VK_ACCESS_2_HOST_READ_BIT);
    }
    else if (imageBarriers != BarrierMode::FragmentCompute || inputs.sync == ComputeSync::Global ||
        (!inputs.output && inputs.sync != ComputeSync::BufferGraph))
    {
        barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, allStages,
                VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
    }
    else if (inputs.sync == ComputeSync::SampleNextMip && inputs.outputLevel + 1 < inputs.output->levels)
    {
        // Only the next compute dispatch samples this mip. The final image transition covers all levels.
        barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    return {};
}

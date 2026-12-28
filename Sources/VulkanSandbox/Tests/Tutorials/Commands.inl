static constexpr VkDescriptorType descriptorType(uint32_t slot)
{
    if (slot == 0)
        return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    if (slot == 14)
        return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    if (slot <= 4)
        return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    if (slot == 12)
        return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    return VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
}

Result<> createSetBindings()
{
    VkDescriptorSetLayoutBinding entries[18]{};
    for (uint32_t i = 0; i < std::size(entries); i++)
    {
        auto& e = entries[i];
        e.binding = i;
        e.descriptorCount = i == 13 ? 4 : 1;
        e.stageFlags = i >= 15 ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_ALL;
        e.descriptorType = descriptorType(i);
    }
    VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    ci.bindingCount = localShadowBinding ? 18u : 15u;
    ci.pBindings = entries;
    EX_TRY(checkResult(vkCreateDescriptorSetLayout(_device, &ci, nullptr, &bindings),
                       "vkCreateDescriptorSetLayout"));
    VkPushConstantRange range{VK_SHADER_STAGE_ALL, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo pi{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pi.setLayoutCount = 1;
    pi.pSetLayouts = &bindings;
    pi.pushConstantRangeCount = 1;
    pi.pPushConstantRanges = &range;
    _pipelineCache.catalog.base.addSet(0, ci);
    _pipelineCache.catalog.base.push = range;
    EX_TRY(checkResult(vkCreatePipelineLayout(_device, &pi, nullptr, &layout), "vkCreatePipelineLayout"));
    const uint32_t sets = maxDraws;
    VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, sets},
                                    {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, sets},
                                    {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 * sets},
                                    {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, sets},
                                    {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, (localShadowBinding ? 14u : 11u) * sets}};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = sets;
    poolInfo.poolSizeCount = uint32_t(std::size(sizes));
    poolInfo.pPoolSizes = sizes;
    descriptorPools.resize(frameCount());
    for (auto& pool : descriptorPools)
        EX_TRY(checkResult(vkCreateDescriptorPool(_device, &poolInfo, nullptr, &pool),
                           "vkCreateDescriptorPool"));
    return {};
}

Result<> createBindings()
{
    std::array<VkSamplerCreateInfo, DescriptorHeaps::samplerCount> filters{};
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    si.maxLod = VK_LOD_CLAMP_NONE;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    filters[0] = si;
    EX_TRY(checkResult(vkCreateSampler(_device, &si, nullptr, &sampler), "vkCreateSampler"));
    si.addressModeU = si.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    filters[1] = si;
    auto& material = filters[DescriptorHeaps::materialSlot];
    material = si;
    if (_config.vulkan.enableSamplerAnisotropy && materialAnisotropy > 1.f)
    {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(_physicalDevice, &props);
        materialAnisotropy = std::min(materialAnisotropy, props.limits.maxSamplerAnisotropy);
        material.anisotropyEnable = VK_TRUE;
        material.maxAnisotropy = materialAnisotropy;
        EX_TRY(checkResult(vkCreateSampler(_device, &material, nullptr, &anisotropicSampler),
                           "vkCreateSampler (material)"));
    }
    else
        materialAnisotropy = 1.f;
    EX_TRY(checkResult(vkCreateSampler(_device, &si, nullptr, &repeatSampler), "vkCreateSampler"));
    si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    filters[2] = si;
    EX_TRY(checkResult(vkCreateSampler(_device, &si, nullptr, &panoramaSampler), "vkCreateSampler"));
    si.magFilter = si.minFilter = VK_FILTER_NEAREST;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    filters[3] = si;
    EX_TRY(checkResult(vkCreateSampler(_device, &si, nullptr, &nearestSampler), "vkCreateSampler"));
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    filters[4] = si;
    EX_TRY(checkResult(vkCreateSampler(_device, &si, nullptr, &nearestRepeatSampler), "vkCreateSampler"));
    si.compareEnable = true;
    si.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    si.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    filters[5] = si;
    EX_TRY(checkResult(vkCreateSampler(_device, &si, nullptr, &compareSampler), "vkCreateSampler"));
    if (_config.vulkan.descriptorHeap)
    {
        heaps = std::make_unique<DescriptorHeaps>();
        auto status = heaps->init(_device, _physicalDevice, _deviceMemoryProperties, frameCount(), maxDraws,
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
        EX_TRY(createSetBindings());
    EX_ASSIGN(uniforms, frameStorage(sizeof(Scene)));
    return {};
}

Result<VkDescriptorSet> createSet(const DescriptorKey& key)
{
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    alloc.descriptorPool = descriptorPools[_frameIndex];
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &bindings;
    VkDescriptorSet set{};
    EX_TRY(checkResult(vkAllocateDescriptorSets(_device, &alloc, &set), "vkAllocateDescriptorSets"));
    ++_stats.setAllocations;

    VkWriteDescriptorSet writes[18]{};
    uint32_t count = 0;
    auto write = [&](uint32_t slot, uint32_t length = 1) -> VkWriteDescriptorSet&
    {
        auto& w = writes[count++];
        w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w.dstSet = set;
        w.dstBinding = slot;
        w.descriptorCount = length;
        w.descriptorType = descriptorType(slot);
        return w;
    };
    for (uint32_t i = 0; i < 5; ++i)
        if (key.buffers[i].buffer)
            write(i).pBufferInfo = &key.buffers[i];
    for (uint32_t i = 0; i < 8; ++i)
        if (key.images[i].imageView)
            write(i + 5).pImageInfo = &key.images[i];
    if (key.images[8].imageView)
        write(13, 4).pImageInfo = &key.images[8];
    if (key.buffers[5].buffer)
        write(14).pBufferInfo = &key.buffers[5];
    for (uint32_t i = 12; i < std::size(key.images); ++i)
        if (key.images[i].imageView)
            write(i + 3).pImageInfo = &key.images[i];

    vkUpdateDescriptorSets(_device, count, writes, 0, nullptr);
    ++_stats.setUpdates;
    return set;
}

Result<> bind(const Inputs& in, VkPipelineBindPoint point = VK_PIPELINE_BIND_POINT_GRAPHICS)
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
        return heaps->bind(cmd, key, in);

    const bool enabled = _stats.descriptorCacheEnabled;
    VkDescriptorSet set = enabled ? descriptorCache.find(key) : VK_NULL_HANDLE;
    if (set)
        ++_stats.setHits;
    else
    {
        EX_ASSIGN(set, createSet(key));
        if (enabled)
            descriptorCache.insert(key, set);
    }

    if (enabled && !descriptorCache.bind(point, set, offset))
    {
        ++_stats.skippedSetBinds;
        return {};
    }
    vkCmdBindDescriptorSets(cmd, point, layout, 0, 1, &set, 1, &offset);
    _stats.bindSet(sampledImages, in.camera ? 2 : 1);
    return {};
}

template <class T = Push> void push(const T& values)
{
    static_assert(sizeof(T) <= sizeof(Push) && sizeof(T) % 4 == 0);
    if (heaps)
        heaps->push(cmd, 0, &values, sizeof(values));
    else
        vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_ALL, 0, sizeof(values), &values);
}

Result<> draw(const Program& program, const Inputs& inputs, const Push& values, uint32_t count,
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

Result<VkPipeline> createCompute(const std::string& name, const TextureTable* table, const fs::path& directory)
{
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.layout = table ? table->layout : layout;
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.pName = "main";
    ShaderModule module;
    EX_TRY(module.load(_device, nullptr, _reload.shaderPath(name, directory)));
    ci.stage.module = module.Get();
    VkPipelineCreateFlags2CreateInfoKHR flags{VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR};
    if (heaps)
        heaps->configure(flags, ci, {&ci.stage, 1});
    VkPipeline pipeline{};
    EX_ASSIGN(pipeline, _pipelineCache.create(ci, {&name, 1}, table ? &table->description : nullptr));
    _debug.name(VK_OBJECT_TYPE_PIPELINE, pipeline, name.c_str());
    return pipeline;
}

Result<> dispatch(const std::string& name, const Inputs& inputs, const Push& values, uint32_t x,
                  uint32_t y = 1, uint32_t z = 1, const TextureTable* table = nullptr)
{
    auto& pipeline = kernels[name];
    if (!pipeline)
        EX_ASSIGN(pipeline, createCompute(name, table, _reload.directory()));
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

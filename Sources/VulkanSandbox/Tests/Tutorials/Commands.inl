Status createBindings()
{
    EX_TRY(samplers.init(_samplerCache, materialAnisotropy));
    materialAnisotropy = samplers.descriptions[TextureSamplers::Material].maxAnisotropy;
    if (_vk.enabled.descriptorHeap)
    {
        heaps = std::make_unique<DescriptorHeaps>();
        auto status = heaps->init(_vk.device, _vk.physicalDevice, _vk.memory, frameCount(), maxDraws,
                                  sizeof(Push), cacheHeapDescriptors, preferLocalHeaps, samplers);
        if (!status)
        {
            if (status.error().result == VK_ERROR_DEVICE_LOST)
                return status;
            std::printf("Descriptor heaps unavailable (%s), using sets\n", status.error().message.c_str());
            heaps.reset();
        }
    }
    if (heaps)
        heaps->describe(_pipelineCache.catalog.base, sizeof(Push));
    else
        EX_TRY(drawBindings.init(_vk, frameCount(), maxDraws, sizeof(Push), localShadowBinding,
                                 _pipelineCache.catalog.base));
    EX_ASSIGN(uniforms, frameStorage(sizeof(Scene)));
    return {};
}

ResourceBindingEncoder<PassInspector> resourceBindings()
{
    return {_encoder.commands(), drawBindings, heaps.get(), samplers, textureTable, *uniforms, _stats, _passes};
}

template <class T = Push> void push(const T& values)
{
    static_assert(sizeof(T) <= sizeof(Push));
    resourceBindings().push(values);
}

// All graphics paths bind the topology used for input primitive statistics.
// Debug lines need push constants only, so they skip descriptor preparation.
Status bindProgram(Program program, const Inputs* inputs = nullptr)
{
    const auto topology = program.inputTopology();
    const bool usesTable = program.usesTextureTable;
    VkPipeline pipeline{};
    EX_ASSIGN(pipeline, graphics(std::move(program)));
    _encoder.bindGraphics(pipeline, topology);
    if (!inputs)
        return {};
    return resourceBindings().submit(VK_PIPELINE_BIND_POINT_GRAPHICS, *inputs, usesTable ? &textureTable : nullptr);
}

Status draw(const Program& program, const Inputs& inputs, const Push& values, uint32_t count,
              uint32_t instances = 1)
{
    EX_TRY(bindProgram(program, &inputs));
    push(values);
    _encoder.draw(count, instances);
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
    if (_rendering)
        return fail(ErrorKind::InvalidState, "Compute dispatch inside dynamic rendering");

    VkPipeline pipeline{};
    EX_ASSIGN(pipeline, _pipelines.compute(name, pipelineTarget(table, VK_PIPELINE_BIND_POINT_COMPUTE)));
    EX_TRY(_passes.record(cmd, _stats.drawCalls, name, [&]() -> Status
    {
        _encoder.bindCompute(pipeline);
        EX_TRY(resourceBindings().submit(VK_PIPELINE_BIND_POINT_COMPUTE, inputs, table));
        push(values);
        // A previous draw may still be reading persistent simulation buffers on this queue.
        if (firstDispatch)
        {
            barrier(allStages, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                    VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
            firstDispatch = false;
        }
        _encoder.dispatch(x, y, z);
        return {};
    }, {x, y, z}));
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

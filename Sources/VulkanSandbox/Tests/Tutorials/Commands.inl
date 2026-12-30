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
    BarrierEncoder(_encoder.commands()).memory(srcStage, src, dstStage, dst, origin);
}

Status dispatch(const std::string& name, const Inputs& inputs, const Push& values, uint32_t x,
                  uint32_t y = 1, uint32_t z = 1, const TextureTable* table = nullptr)
{
    if (rendering.active())
        return fail(ErrorKind::InvalidState, "Compute dispatch inside dynamic rendering");

    VkPipeline pipeline{};
    EX_ASSIGN(pipeline, _pipelines.compute(name, pipelineTarget(table, VK_PIPELINE_BIND_POINT_COMPUTE)));
    EX_TRY(_passes.record(cmd, _stats.drawCalls, name, [&]() -> Status
    {
        _encoder.bindCompute(pipeline);
        EX_TRY(resourceBindings().submit(VK_PIPELINE_BIND_POINT_COMPUTE, inputs, table));
        push(values);
        resourceStates.beforeCompute(cmd);
        _encoder.dispatch(x, y, z);
        return {};
    }, {x, y, z}));
    resourceStates.afterCompute(cmd, inputs);
    return {};
}

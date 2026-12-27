// Included by SceneRenderer. The histogram and adaptation history live on the GPU.
// Only the ImGui/trace reading is delayed by the number of frames in flight.
struct Exposure
{
    struct Settings
    {
        bool automatic{};
        float compensation{}, darkRate = 1.5f, brightRate = 4.f;
    } settings;

    struct Slot
    {
        Buffer* buffer{};
        std::span<vec4> mapped;
        uint64_t frame{};
        bool pending{};
    };

    Buffer *histogram{}, *history{};
    std::vector<Slot> slots;
    std::optional<vec4> reading;
    uint64_t frames{};
    bool valid{};

    void reset()
    {
        valid = false;
        reading.reset();
        for (auto& slot : slots)
            slot.pending = false;
    }

    void complete(uint32_t index, bool trace)
    {
        if (index >= slots.size() || !slots[index].pending)
            return;
        auto& slot = slots[index];
        const vec4 value = slot.mapped.front();
        reading = value;
        slot.pending = false;
        if (trace)
            std::printf("glTF meter %llu | EV %.6f | target %.6f | logL %.6f | multiplier %.6f\n",
                        static_cast<unsigned long long>(slot.frame), value.y, value.z, value.w, value.x);
    }
};

static Result<> meterExposure(RasterLesson& app, Exposure& meter, Inputs& display, const Push& sky)
{
    const auto& settings = meter.settings;
    if (!(settings.compensation >= -3.f && settings.compensation <= 3.f &&
          settings.darkRate >= .1f && settings.darkRate <= 10.f &&
          settings.brightRate >= .1f && settings.brightRate <= 10.f))
        return fail(ErrorKind::InvalidState, "Invalid exposure compensation or adaptation rates");

    constexpr uint32_t width = 16, height = 9, bins = 64;
    if (!meter.history)
    {
        const auto allocate = [&](VkDeviceSize bytes) -> Result<Buffer*>
        {
            auto& buffer = app.buffers.emplace_back();
            EX_TRY(buffer.init(app._device, app._deviceMemoryProperties, bytes,
                               VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | app.addressUsage(),
                               nullptr, BufferMemory::DeviceLocal));
            return &buffer;
        };
        EX_ASSIGN(meter.histogram, allocate(width * height * bins * sizeof(uint32_t)));
        EX_ASSIGN(meter.history, allocate(sizeof(float)));
        meter.slots.resize(app.frameCount());
        for (auto& slot : meter.slots)
        {
            EX_ASSIGN(slot.buffer, app.storage(sizeof(vec4)));
            EX_ASSIGN(slot.mapped, slot.buffer->mapped<vec4>());
        }
    }

    // Meter the resolved scene with the same background as the display pass.
    // The global compute barriers cover histogram -> reduction -> fragment reads.
    using Access = PassInspector::Access;
    app.sample(display.textures[0]);
    Inputs input{.vertices = meter.histogram, .textures = display.textures, .cube = display.cube,
                 .storageAccess = {Access::Target}};
    EX_TRY(app.dispatch(display.cube ? "BistroSceneIBLHistogram.comp" : "BistroSceneHistogram.comp",
                        input, sky, width, height));

    auto& slot = meter.slots[app._frameIndex];
    Push adapt;
    adapt.params = vec4(app.delta, settings.compensation, settings.darkRate, settings.brightRate);
    adapt.mode = ivec4(width * height, int(meter.valid), 0, 0);
    EX_TRY(app.dispatch("BistroExposure.comp",
                        {.vertices = meter.histogram, .instances = slot.buffer, .extra = meter.history,
                         .storageAccess = {Access::Input, Access::Target, Access::ReadWrite}}, adapt, 1));
    app.barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);

    display.instances = slot.buffer;
    display.storageAccess[1] = Access::Input;
    slot.frame = meter.frames++;
    slot.pending = true;
    meter.valid = true;
    return {};
}

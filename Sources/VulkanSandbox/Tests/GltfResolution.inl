// Included by GltfViewerApp. The image pool owns the allocations until the next resize.
// Only raster-sized bindings change. Display history, lens effects, shadows and probes stay live.
struct RasterTargets
{
    Texture *color{}, *depth{}, *clouds{}, *motion{};
    InstancedScene::OcclusionTargets occlusion;
    InstancedScene::WaterImages water;
    SceneRenderer::ScreenReflections::Targets reflections;
    SceneRenderer::AmbientOcclusion::Targets ao;
    SceneRenderer::GlobalIllumination::Targets gi;
    SceneRenderer::ContactShadows::Targets contacts;
    SceneRenderer::VolumetricLighting::Targets volume;

    void exchange(GltfViewerApp& app)
    {
        std::swap(color, app.color);
        std::swap(depth, app.depth);
        std::swap(clouds, app._environment.clouds.layer);
        std::swap(motion, app._antialiasing.targets.motion);
        std::swap(occlusion, app._scene.occlusion);
        std::swap(water, static_cast<InstancedScene::WaterImages&>(app._scene.waterTargets));
        std::swap(reflections, app._reflections.targets);
        std::swap(ao, app._ao.targets);
        std::swap(gi, app._gi.targets);
        std::swap(contacts, app._contact.targets);
        std::swap(volume, app._volume.targets);
    }
};

Resolution _drs;
bool _traceResolution{};
std::array<RasterTargets, Resolution::scales.size()> _rasterCache{};
std::vector<Resolution::Sample> _resolutionSlots;
int _activeLevel{};

bool canScale() const
{
    return _taa && !maskView() && !reflectionView() && !(_csm && _csmView);
}

VkExtent2D scaledExtent(uint32_t percent) const
{
    const auto scaled = [percent](uint32_t pixels)
    {
        return std::max(1u, (pixels * percent + 50u) / 100u);
    };
    return {scaled(extent.width), scaled(extent.height)};
}

VkExtent2D cameraExtent() const override
{
    // Resize always seeds dynamic mode with a native camera.
    return !_drs.enabled && canScale() ? scaledExtent(_tsrScale) : extent;
}

void resetResolution()
{
    _rasterCache = {};
    _activeLevel = 0;
    _drs.reset();
    _resolutionSlots.assign(frameCount(), {});
    _antialiasing.dynamicResolution = _drs.enabled;
    if (_drs.enabled)
        std::printf("glTF DRS | target %d FPS | budget %.3f ms | display %ux%u\n",
                    _drs.fps, _drs.budget(), extent.width, extent.height);
}

bool measureResolution() const
{
    return sceneView() && !focusView() && !blurView() && !(_bloom.settings.enabled && _bloom.settings.preview);
}

Result<> selectResolution()
{
    const int next = canScale() ? _drs.level : 0;
    if (_activeLevel != next)
    {
        auto& incoming = _rasterCache[next];
        const bool cached = incoming.color != nullptr;
        if (!cached)
        {
            const auto size = scaledExtent(Resolution::scales[next]);
            EX_ASSIGN(incoming.color, texture(size));
            EX_ASSIGN(incoming.depth, texture(size, depthFormat));
        }

        // The active entry is empty. Park the old bindings, then take the new ones.
        _rasterCache[_activeLevel].exchange(*this);
        incoming.exchange(*this);
        _activeLevel = next;
        result = color;

        // Never read a dormant level's history. The full-size TSR history and the
        // previous node transforms still describe the immediately preceding frame.
        _scene.resetHistory();
        _scene.waterTargets.valid = false;
        _reflections.resetHistory();
        _ao.resetHistory();
        _gi.resetHistory();
        std::printf("glTF DRS | scale %u%% | raster %ux%u | %s | history %llu\n",
                    Resolution::scales[next], color->extent.width, color->extent.height,
                    cached ? "reuse" : "allocate", static_cast<unsigned long long>(_antialiasing.targets.frames));
    }

    // Only feed ordinary scene frames to the controller. A slot may complete after a level switch.
    if (measureResolution())
        _resolutionSlots[_frameIndex] = {_activeLevel, true};
    return {};
}

void completeResolution(const RenderStats& frame)
{
    const auto sample = std::exchange(_resolutionSlots[_frameIndex], Resolution::Sample{});
    if (sample.level < 0)
        return;

    _drs.complete(sample, frame.gpuMs);
    const auto& n = _drs.frames;
    const auto count = n[0] + n[1] + n[2] + n[3];
    if (_traceResolution)
        std::printf("glTF DRS frame %u | scale %u%% | GPU %.6f ms | next %u%%\n", count,
                    Resolution::scales[sample.level], frame.gpuMs.value_or(-1.), Resolution::scales[_drs.level]);
    if (count == 1 && !_drs.timed)
        std::printf("glTF DRS | waiting for GPU timestamps\n");
    if (count % 60 == 0)
        std::printf("glTF DRS | frames 100/85/75/67 %u %u %u %u | changes %u | over budget %u/%u\n",
                    n[0], n[1], n[2], n[3], _drs.changes, _drs.overBudget, _drs.timed);
}

void resolutionControls()
{
    if (ImGui::Checkbox("Dynamic resolution", &_drs.enabled))
        targetsDirty = true;

    if (_drs.enabled)
    {
        if (ImGui::SliderInt("Target FPS", &_drs.fps, Resolution::minFps, Resolution::maxFps,
                             "%d", ImGuiSliderFlags_AlwaysClamp))
        {
            // Samples submitted for a different budget must not influence the new one.
            _drs.reset();
            _drs.level = _activeLevel;
            _resolutionSlots.assign(frameCount(), {});
        }
        ImGui::Text("GPU budget %.2f ms", _drs.budget());
        if (!measureResolution())
            ImGui::TextDisabled("Dynamic resolution paused in diagnostic views");
        else if (!_drs.timed)
            ImGui::TextDisabled("Waiting for GPU timestamps");
        else if (_drs.filteredMs)
            ImGui::Text("Filtered GPU %.2f ms", _drs.filteredMs);
        else
            ImGui::TextDisabled("Warming up GPU timings");
        const auto& n = _drs.frames;
        ImGui::Text("Frames 100/85/75/67   %u / %u / %u / %u", n[0], n[1], n[2], n[3]);
        ImGui::Text("Changes %u   Over budget %u / %u", _drs.changes, _drs.overBudget, _drs.timed);
    }
    else
    {
        constexpr const char* labels[] = {"Native TAA", "TSR 85%", "TSR 75%", "TSR 67%"};
        static_assert(IM_ARRAYSIZE(labels) == Resolution::scales.size());
        const auto& scales = Resolution::scales;
        int level = int(std::ranges::find(scales, _tsrScale) - scales.begin());
        if (ImGui::Combo("Temporal resolution", &level, labels, IM_ARRAYSIZE(labels)))
            _tsrScale = scales[level];
    }
    const auto scale = !canScale() ? 100u : _drs.enabled ? Resolution::scales[_drs.level] : _tsrScale;
    const auto size = scaledExtent(scale);
    ImGui::TextDisabled("Scale %u%%   Raster %ux%u   Display %ux%u", scale, size.width, size.height,
                        extent.width, extent.height);
}

// Sample the same detailed page as the water mesh. The distant horizon
// has no resident collision data and must not accept screen-space clicks.
static bool lakeAt(const InstancedScene& scene, vec2 xz, float level)
{
    const auto bed = scene.lakeBed(xz);
    return bed && *bed < level;
}

// The head follows the stern every frame. The remaining samples are
// deposited in world space at 300 ms intervals, even on a curved course.
static void followHull(InstancedScene::WaterInteraction& water, size_t index, vec2 center,
                       vec2 forward, float speed, float halfLength, float beam)
{
    auto& wakes = water.wakes;
    auto it = std::find_if(wakes.begin(), wakes.end(), [index](const auto& w) { return w.count && w.object == index; });
    const vec2 stern = center - forward * halfLength;
    if (it == wakes.end())
    {
        // Several glTF material primitives may describe the same hull.
        for (const auto& w : wakes)
            if (w.count && dot(forward, w.forward) > .85f &&
                length(center - vec2(w.path[0]) - w.forward * w.length) < std::max(beam, w.beam))
                return;
        it = std::find_if(wakes.begin(), wakes.end(), [](const auto& w) { return !w.count; });
        if (it == wakes.end())
            return;
    }

    auto& w = *it;
    // A transform edit or an abrupt reversal should not draw a line
    // across the lake between unrelated stern positions.
    if (!w.count || w.path[0].z > .3f || dot(w.forward, forward) < .5f ||
        length(stern - vec2(w.path[0])) > .08f + 2.f * speed * w.path[0].z)
    {
        w.object = index;
        w.count = 2;
        w.path[1] = vec4(stern, 0.f, speed);
        ++water.wakeSamples;
    }
    else if (w.path[1].z >= .3f)
    {
        const float age = w.path[1].z - .3f;
        const auto anchor = mix(w.path[0], vec4(stern, 0.f, speed),
                                std::clamp(1.f - age / std::max(.0001f, w.path[0].z), 0.f, 1.f));
        w.count = std::min(w.count + 1, uint32_t(w.path.size()));
        std::move_backward(w.path.begin() + 1, w.path.begin() + w.count - 1, w.path.begin() + w.count);
        w.path[1] = anchor;
        ++water.wakeSamples;
    }
    w.forward = forward;
    w.length = halfLength;
    w.beam = beam;
    w.path[0] = vec4(stern, 0.f, speed);
}

static void publishWakes(InstancedScene::WaterInteraction& water, Params& p)
{
    p.wakeSettings = vec4(water.trail, water.bow, water.foam, 0.f);
    for (const auto& w : water.wakes)
    {
        if (!w.count)
            continue;
        auto& dst = p.wakes[water.activeWakes++];
        dst.hull = vec4(vec2(w.path[0]), w.forward);
        dst.shape = vec4(w.length, w.beam, w.path[0].w, float(w.count));
        const vec2 bow = vec2(w.path[0]) + w.forward * (2.f * w.length);
        vec2 lo = bow, hi = bow;
        float spread = 0.f;
        for (uint32_t j = 0; j < w.count; ++j)
        {
            dst.path[j] = w.path[j];
            lo = glm::min(lo, vec2(w.path[j]));
            hi = glm::max(hi, vec2(w.path[j]));
            spread = std::max(spread, w.path[j].z * w.path[j].w);
        }
        const float pad = 2.5f * w.beam + .5f * spread + .07f;
        dst.bounds = vec4(lo - pad, hi + pad);
    }
    p.waterResponse.w = float(water.activeWakes);
}

static void publishEngine(const PropellerWash& engine, Params& p)
{
    if (!engine.count || (engine.strength == 0.f && engine.spray == 0.f))
        return;

    vec2 lo(engine.packets[0].source), hi = lo;
    uint32_t airborne = 0;
    for (uint32_t i = 0; i < engine.count; ++i)
    {
        const auto& packet = engine.packets[i];
        p.wash[i] = packet;
        const float reach = 2.5f * (packet.jet.z + .16f * packet.source.z);
        lo = glm::min(lo, vec2(packet.source) - reach);
        hi = glm::max(hi, vec2(packet.source) + reach);
        if (engine.spray > 0.f && packet.source.z < .46f)
            ++airborne;
    }
    p.washSettings = vec4(float(engine.count), engine.strength, engine.spray, float(airborne));
    p.washBounds = vec4(lo, hi);
}

static void updateWaterImpacts(InstancedScene& scene, Params& p, float dt, bool cut, bool composite)
{
    auto& water = scene.interaction;
    const bool impacts = water.ripples > 0.f || water.splashes > 0.f;
    const bool boats = water.trail > 0.f || water.bow > 0.f;
    const bool enabled = composite && !scene.showGroundLod && p.ground.x != 3.f &&
                         p.climate.w != 2.f && p.settings.w == 0.f &&
                         scene.groundShading.underwaterView != HeightField::Shading::UnderwaterTIR &&
                         (impacts || boats || water.engine.count);
    water.activeWakes = 0;
    for (auto& w : water.wakes)
    {
        for (uint32_t j = 0; j < w.count; ++j)
            w.path[j].z += dt;
        if (cut || !enabled || !boats || (w.count && w.path[0].z >= 1.5f))
            w.count = 0;
    }
    if (!impacts)
        water.count = 0;
    if (cut || !enabled)
    {
        water.count = 0;
        water.camera = {};
        for (auto& object : water.objects)
            object.valid = false;
    }
    if (!enabled)
    {
        water.click.reset();
        return;
    }

    for (uint32_t i = 0; i < water.count; ++i)
        water.hits[i].z += dt;
    while (water.count && water.hits[water.count - 1].z >= 2.6f)
        --water.count;

    const float level = p.water.x;
    const auto emit = [&](vec2 xz, float power, uint32_t& counter)
    {
        if (!impacts)
            return;
        if (!lakeAt(scene, xz, level))
        {
            ++water.rejected;
            return;
        }
        // Adjacent submeshes can hit the same spot in a single frame.
        for (uint32_t i = 0; i < water.count && water.hits[i].z < .055f; ++i)
        {
            auto& hit = water.hits[i];
            if (length(vec2(hit) - xz) < .07f)
            {
                hit.w = std::max(hit.w, power);
                return;
            }
        }
        water.count = std::min(water.count + 1, uint32_t(water.hits.size()));
        std::move_backward(water.hits.begin(), water.hits.begin() + water.count - 1, water.hits.begin() + water.count);
        std::move_backward(water.launch.begin(), water.launch.begin() + water.count - 1, water.launch.begin() + water.count);
        water.launch[0] = xz;
        water.hits[0] = vec4(xz, 0.f, power);
        ++counter;
    };

    for (uint32_t i = 0; i < water.collisionCount; ++i)
        emit(vec2(water.collisions[i]), water.collisions[i].z, water.collisionSplashes);
    water.collisionCount = 0;

    // Sweep the vertical interval of each transformed mesh, including a
    // complete crossing between frames. Distance-based spacing keeps a
    // slow horizontal wake independent of frame rate.
    const auto trace = [&](InstancedScene::WaterInteraction::Contact& track, vec3 point, float half)
    {
        const vec2 xz(point.x, point.z);
        if (!track.valid)
            track.last = xz;
        else
        {
            const float a = track.previous.y - level;
            const float b = point.y - level;
            const bool down = a > track.halfHeight && b <= half;
            const bool up = a < -track.halfHeight && b >= -half;
            if (down || up)
            {
                const float from = down ? a - track.halfHeight : a + track.halfHeight;
                const float to = down ? b - half : b + half;
                const vec3 contact = mix(track.previous, point, from / (from - to));
                track.last = vec2(contact.x, contact.z);
                const float speed = std::abs(from - to) / std::max(dt, .001f);
                emit(track.last, std::clamp(.24f + .7f * speed, .24f, 1.5f), water.crossings);
            }
            else if (std::abs(b) > half)
                track.last = xz;
            else if (length(xz - track.last) >= .12f)
            {
                emit(xz, .33f, water.strokes);
                track.last = xz;
            }
        }
        track.previous = point;
        track.halfHeight = half;
        track.valid = true;
    };
    trace(water.camera, p.eye, .012f);
    const vec2 shift = water.current * std::clamp(dt, 0.f, .1f);
    for (size_t i = 0; i < water.objects.size(); ++i)
    {
        const auto& object = scene.objects[i];
        const auto& node = scene.graph[object.node];
        const bool grouped = !water.hulls.empty();
        if (!node.worldVisible || (grouped && !water.hulls[i]))
        {
            water.objects[i].valid = false;
            continue;
        }
        auto& track = water.objects[i];
        const auto& box = grouped ? water.hulls[i]->box : scene.ranges[object.mesh].bounds;
        vec3 center = vec3(node.world * vec4(box.center, 1.f));
        if (grouped)
        {
            center.x = water.hulls[i]->course.x;
            center.z = water.hulls[i]->course.y;
        }
        const float half = Math::Frustum::ProjectedRadius(box, vec3(transpose(node.world)[1]));
        // Use motion through the water, not over the ground. Once a
        // drifting hull catches the current it stops making new waves.
        if (track.valid)
            track.last += shift;
        if (boats && track.valid && dt > 0.f && std::abs(center.y - level) <= half &&
            std::abs(track.previous.y - level) <= track.halfHeight)
        {
            const vec2 xz(center.x, center.z);
            const vec2 delta = xz - vec2(track.previous.x, track.previous.z) - shift;
            const float distance = length(delta);
            if (distance > .025f * dt && distance <= 3.f * dt && lakeAt(scene, xz, level))
            {
                const vec2 forward = delta / distance;
                const auto radius = [&](vec2 axis)
                {
                    const auto local = transpose(mat3(node.world)) * vec3(axis.x, 0.f, axis.y);
                    return std::clamp(Math::Frustum::ProjectedRadius(box, local), .035f, .6f);
                };
                followHull(water, i, xz, forward, std::min(distance / dt, 1.5f),
                           radius(forward), radius(vec2(-forward.y, forward.x)));
            }
        }
        trace(track, center, half);
    }
    if (water.scripted && p.water.w >= .5f)
    {
        emit(*water.scripted, 1.f, water.clicks);
        water.scripted.reset();
    }
    if (water.click)
    {
        emit(*water.click, 1.f, water.clicks);
        water.click.reset();
    }
    p.waterResponse = vec4(float(water.count), water.ripples, water.splashes, 0.f);
    std::copy_n(water.hits.begin(), water.count, p.impacts.begin());
    if (boats)
        publishWakes(water, p);
    publishEngine(water.engine, p);
}

// Included by SceneRenderer.
static constexpr float mirrorScale = .84f;

static VkExtent2D mirrorExtent(VkExtent2D extent, bool quarter)
{
    const uint32_t divisor = quarter ? 4 : 2;
    return {(extent.width + divisor - 1) / divisor, (extent.height + divisor - 1) / divisor};
}

// Estimate the two image weights on a flat interface, without waiting for
// depth readback. Stable rays deliberately ignore jitter and wave animation.
static vec2 waterContribution(const Params& p, const mat4& stableVP)
{
    const auto corners = Math::Frustum::WorldCorners(stableVP, Math::Frustum::NearNO);
    if (!corners)
        return vec2(1.f);

    constexpr int columns = 16, rows = 10;
    const auto& c = *corners;
    const float eta = p.waterLight.z;
    vec2 weight{};
    for (int y = 0; y < rows; ++y)
    {
        const float v = (y + .5f) / rows;
        const vec3 left = mix(c[4], c[6], v) - p.eye;
        const vec3 right = mix(c[5], c[7], v) - p.eye;
        for (int x = 0; x < columns; ++x)
        {
            const vec3 ray = mix(left, right, (x + .5f) / columns);
            if (ray.y <= p.water.x - p.eye.y)
                continue;

            // Match the dielectric Fresnel term in BistroUnderwater.glsl.
            // Refraction strength steers the ray, it does not fade the shore.
            const float ci = normalize(ray).y;
            const float k = 1.f - eta * eta * (1.f - ci * ci);
            float reflectance = 1.f;
            if (k > 0.f)
            {
                const float ct = std::sqrt(k);
                const float rs = (eta * ci - ct) / (eta * ci + ct);
                const float rp = (ci - eta * ct) / (ci + eta * ct);
                reflectance = .5f * (rs * rs + rp * rp);
            }
            weight += vec2(reflectance * p.waterOptics.x, 1.f - reflectance);
        }
    }
    return weight / float(columns * rows);
}

static bool quarterCapture(int mode, float weight, bool reduced)
{
    if (mode != HeightField::Shading::WaterAdaptive)
        return mode == HeightField::Shading::WaterQuarter;
    return weight < (reduced ? .30f : .20f);
}

static mat4 waterMirror(float level)
{
    mat4 mirror(1.f);
    mirror[1][1] = -1.f;
    mirror[3][1] = 2.f * level;
    return mirror;
}

static mat4 mirrorVP(const mat4& vp, float level)
{
    // A second reflection in clip X restores winding without changing the
    // normal matrix or the mirrored-transform flag of individual objects.
    mat4 projection(1.f);
    projection[0][0] = -mirrorScale;
    projection[1][1] = mirrorScale;
    return projection * vp * waterMirror(level);
}

// Read the uncompressed commands from the previous use of this frame slot.
// No GPU wait or count readback is needed to submit the current reflection.
Status mirrorFeedback(RasterLesson& app, InstancedScene& scene, float pixels, bool air)
{
    auto& targets = air ? scene.waterTargets.shore : static_cast<InstancedScene::CaptureStats&>(scene.waterTargets);
    auto& mirror = air ? scene.shore : scene.mirror;
    auto& slot = mirror.completed[app._frameIndex];
    targets.feedback = slot.count == mirror.count && slot.stride == mirror.stride && slot.pixels == pixels;
    slot = {mirror.count, mirror.stride, pixels};
    if (!targets.feedback)
        return {};

    std::span<VkDrawIndexedIndirectCommand> previous;
    EX_ASSIGN(previous, mirror.commands->mapped<VkDrawIndexedIndirectCommand>());
    targets.levels = {};
    targets.triangles = 0;
    uint32_t commands = 0;
    for (uint32_t i = 0; i < mirror.count; ++i)
    {
        const auto& draw = previous[i];
        if (!draw.instanceCount)
            continue;
        ++commands;
        targets.levels[i % mirror.stride] += draw.instanceCount;
        targets.triangles += uint64_t(draw.indexCount / 3) * draw.instanceCount;
        app._stats.geometry(draw.indexCount, draw.instanceCount, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    }
    if (!targets.reported)
    {
        std::printf("glTF %s LOD | pixels %.2f | levels %u/%u/%u | triangles %llu | commands %u/%u\n",
                    air ? "shore" : "reflection", pixels, targets.levels[0], targets.levels[1], targets.levels[2],
                    static_cast<unsigned long long>(targets.triangles), commands, mirror.count);
        targets.reported = true;
    }
    return {};
}

// Reuse the main view's unculled input and material groups, never its
// visible list, Hi-Z pyramid, transition history or shadow command slots.
Status cullWater(RasterLesson& app, InstancedScene& scene, const Params& p,
                   const mat4& vp, vec3 eye, bool air)
{
    using Access = PassInspector::Access;
    auto& mirror = air ? scene.shore : scene.mirror;
    const auto& gpu = scene.gpu;
    const auto groups = uint32_t(gpu.batches.size());
    const auto candidates = uint32_t(gpu.candidateCount);
    const auto bytes = candidates * sizeof(InstancedScene::Transform);
    const auto& targets = scene.waterTargets;
    const auto& scale = air ? targets.shoreScale : targets.bottomScale;
    const auto height = mirrorExtent(app.color->extent, scale.quarter).height;
    const float focal = .5f * float(height) * length(vec3(transpose(vp)[1]));
    const bool canSelect = gpu.hasLods && focal > 0.f && bytes <= gpu.maxStorageRange / 3 &&
                           (!scene.stats.bindless || groups <= gpu.maxDraws / 3);
    const float pixels = canSelect ? scene.groundShading.reflectionPixels : 0.f;
    mirror.stride = pixels > 0.f ? 3u : 1u;
    mirror.count = groups * mirror.stride;
    const auto commandBytes = mirror.count * sizeof(VkDrawIndexedIndirectCommand);
    if (!mirror.visible || mirror.visible->size() < bytes * mirror.stride)
        EX_ASSIGN(mirror.visible, app.frameStorage(bytes * mirror.stride));
    if (!mirror.commands || mirror.commands->size() < commandBytes)
    {
        EX_ASSIGN(mirror.commands, app.frameStorage(commandBytes));
        mirror.completed = {};
    }
    EX_TRY(mirrorFeedback(app, scene, pixels, air));

    Cull params{};
    params.camera = Math::Frustum::ExtractPlanes(vp, Math::Frustum::NearNO);
    params.cameraVP = vp;
    const auto sourceBase = scene.stats.temporal ? scene.streamTail() - candidates : 0u;
    const bool plant = !scene.grassNodes.empty();
    params.config = {candidates, mirror.count, sourceBase, uint32_t(plant)};
    params.eyeLod = {eye, pixels > 0.f ? pixels / focal : 0.f};
    params.limits = {0.f, p.water.x, !air && p.waterLight.z > 0.f ? -1.f : 1.f, 0.f};
    params.jobs[0] = {0, 1, 0, 0}; // Camera frustum, first and only output list.
    params.impostorRatio = pixels > 0.f ? scene.impostorPixels / focal : 0.f;
    params.forestTree = scene.forestTree;
    EX_ASSIGN(mirror.constants, app.writeUniforms(&params, sizeof(params)));

    auto* source = scene.stats.temporal ? scene.stream : gpu.input;
    if (plant)
    {
        if (!mirror.input || mirror.input->size() < bytes)
            EX_ASSIGN(mirror.input, app.frameStorage(bytes));
        const Inputs prepare{.vertices = source,
                             .instances = gpu.groups, .extra = mirror.input, .constants = mirror.constants,
                             .storageAccess = {Access::Input, Access::Input, Access::Target},
                             .sync = ComputeSync::Global};
        EX_TRY(app.dispatch("BistroGltfMirrorInput.comp", prepare, {}, gpu.firstGrassBatch));
        EX_TRY(scatterGrass(app, scene, mirror.input, 0, [&](size_t node)
        {
            auto root = scene.instance(node, scene.grass.mesh, scene.grass.material);
            if (!scene.graph[node].worldVisible)
                root.normalY.w = 1.f;
            return root;
        }));
        source = mirror.input;
    }

    const Inputs cull{.vertices = source, .instances = gpu.groups,
                      .extra = mirror.visible, .auxiliary = mirror.commands, .constants = mirror.constants,
                      .storageAccess = {Access::Input, Access::Input, Access::Target, Access::Target},
                      .sync = ComputeSync::IndirectInstances};
    EX_TRY(app.dispatch("BistroGltfMirrorCull.comp", cull, {}, groups));
    if (scene.stats.bindless)
    {
        if (!mirror.compacted || mirror.compacted->size() < commandBytes)
            EX_ASSIGN(mirror.compacted, app.frameStorage(commandBytes));
        if (!mirror.counts)
            EX_ASSIGN(mirror.counts, app.frameStorage(sizeof(uint32_t)));
        EX_TRY(compactCommands(app, mirror, {}, 1));
    }
    return {};
}

// Compare the stable view and the inputs that actually shade the mirrored
// geometry. The lake ripples, cloud layer and refraction are composited live.
struct MirrorKey
{
    const InstancedScene* scene;
    Params frame;
    uint64_t revision, dynamicRevision;
    float pixels, impostors, shadowLimit;
    vec2 parallax;
    bool gpu, bindless;

    bool operator==(const MirrorKey&) const = default;
};
std::optional<MirrorKey> _mirrorKey, _shoreKey;
vec4 _mirrorAnimation{}, _shoreAnimation{};
float _causticTime{};

using MirrorAction = InstancedScene::WaterTargets::Action;

// The query surrounds the actual transparent draw, after opaque depth is
// complete. Read only the slot whose frame fence has already signalled.
static Status waterVisibility(RasterLesson& app, InstancedScene& scene)
{
    auto& t = scene.waterTargets;
    const auto slot = app._frameIndex;
    if (t.pending[slot])
    {
        uint64_t samples{};
        const auto result = vkGetQueryPoolResults(app._vk.device, scene.waterQueries, slot, 1, sizeof(samples),
                                                   &samples, sizeof(samples), VK_QUERY_RESULT_64_BIT);
        if (result != VK_NOT_READY)
            EX_TRY(checkResult(result, "vkGetQueryPoolResults (water visibility)"));
        t.hidden = result == VK_SUCCESS && samples == 0;
        t.pending[slot] = false;
    }
    vkCmdResetQueryPool(app.cmd, scene.waterQueries, slot, 1);
    t.query = true;
    return {};
}

static bool waterInView(const InstancedScene& scene, const mat4& stableVP, VkExtent2D extent)
{
    if (!scene.waterObject)
        return true;
    const auto& water = *scene.waterObject;
    const auto& node = scene.graph[water.node];
    if (!node.worldVisible)
        return false;

    // Include a pixel of guard band for the camera's temporal jitter.
    auto vp = stableVP;
    const vec2 scale = vec2(extent.width, extent.height) / vec2(extent.width + 2, extent.height + 2);
    for (int i = 0; i < 4; ++i)
    {
        vp[i].x *= scale.x;
        vp[i].y *= scale.y;
    }
    const auto& bounds = scene.ranges[water.mesh].bounds;
    const auto planes = Math::Frustum::ExtractPlanes(vp, Math::Frustum::NearNO);
    if (!Math::Frustum::Visible(planes, node.world, bounds))
        return false;

    // A lake extending behind the eye can overlap all six half-spaces
    // individually even when the entire frustum lies above the water.
    if (const auto corners = Math::Frustum::WorldCorners(vp, Math::Frustum::NearNO))
    {
        const auto up = transpose(node.world)[1];
        const float y = dot(up, vec4(bounds.center, 1));
        const float radius = Math::Frustum::ProjectedRadius(bounds, vec3(up)) + 1e-4f;
        const auto [low, high] = std::ranges::minmax(*corners, {}, [](vec3 v) { return v.y; });
        return low.y <= y + radius && high.y >= y - radius;
    }
    return true;
}

// A short camera-only change may reuse the last capture. Keep comparing
// against the real capture, never against a previously warped image.
static bool canReprojectMirror(const MirrorKey& capture, MirrorKey current)
{
    const auto& from = capture.frame;
    auto& to = current.frame;
    const float height = std::abs(from.eye.y - from.water.x);
    if (distance(from.eye, to.eye) > std::min(.06f, .12f * height))
        return false;

    // Bound pan, tilt and roll to about two degrees. A zoom or aspect
    // change gets a new capture even when the eye remains stationary.
    const auto oldRows = transpose(from.vp);
    const auto newRows = transpose(to.vp);
    for (int i : {0, 1, 3})
    {
        const vec3 a(oldRows[i]), b(newRows[i]);
        const float scale = length(a);
        if (!(scale > 0.f && std::abs(length(b) - scale) < .0001f * scale &&
              distance(a, b) < .035f * scale))
            return false;
    }

    to.eye = from.eye;
    to.vp = from.vp;
    // Snapping a cascade to a new shadow texel follows the camera. Its
    // scale, splits and the light projection must still match.
    for (size_t i = 0; i < to.cascades.size(); ++i)
    {
        to.cascades[i].x = from.cascades[i].x;
        to.cascades[i].y = from.cascades[i].y;
    }
    return current == capture;
}

Status reprojectMirror(RasterLesson& app, InstancedScene& scene, const mat4& stableVP)
{
    auto& t = scene.waterTargets;
    if (!t.reprojected)
        EX_ASSIGN(t.reprojected, app.texture(t.planar->extent, hdr));

    // The mirror vertex shader maps OpenGL clip Z to Vulkan device depth.
    // Compose in double precision to keep the near/far cancellation off the GPU.
    const auto& capture = _mirrorKey->frame;
    const auto projection = [&](const mat4& vp)
    {
        glm::dmat4 remap(1.0);
        remap[2][2] = remap[3][2] = .5;
        return remap * glm::dmat4(mirrorVP(vp, capture.water.x));
    };
    const auto previous = projection(capture.vp);
    const auto current = projection(stableVP);
    const auto fromCurrent = inverse(current);
    struct alignas(16) History
    {
        mat4 toHistory, toCurrent;
        vec4 waterPlane;
    };
    const History history{mat4(previous * fromCurrent), mat4(current * inverse(previous)),
                          vec4(transpose(fromCurrent) * glm::dvec4(0, 1, 0, -capture.water.x))};
    Inputs inputs{.textures = {t.planar, t.planarDepth}};
    EX_ASSIGN(inputs.constants, app.writeUniforms(&history, sizeof(history)));
    app.sampleTogether({t.planar, t.planarDepth});
    EX_TRY(app.begin({t.reprojected}));
    auto warped = app.fullscreen("BistroWaterReproject.frag", inputs);
    app.end();
    if (!warped)
        return warped;
    app.sample(t.reprojected);
    ++t.reprojections;
    return {};
}

MirrorKey captureKey(const InstancedScene& scene, const Params& p, const mat4& stableVP, bool gpu) const
{
    const auto& shading = scene.groundShading;
    Params stable = p;
    stable.vp = stableVP;
    stable.positionStep.x = stable.positionStep.y = 0.f;
    stable.weather.z = stable.water.w = 0.f;
    stable.lakeFlow = vec4(0.f);
    stable.clouds.y = stable.clouds.z = 0.f;
    return {&scene, stable, scene.staticRevision, scene.dynamicRevision,
            shading.reflectionPixels, scene.impostorPixels, scene.stats.shadowLimit,
            parallaxSettings(), gpu, scene.stats.bindless};
}

vec4 captureAnimation(const InstancedScene& scene, const Params& p) const
{
    return {scene.wind.active() ? p.positionStep.x : 0.f, weather.rain > 0.f ? p.weather.z : 0.f,
            p.clouds.y, p.clouds.z};
}

Status finishCaptureSlot(RasterLesson& app, InstancedScene& scene, bool air)
{
    auto& slot = (air ? scene.shore : scene.mirror).completed[app._frameIndex];
    if (slot.count)
    {
        EX_TRY(mirrorFeedback(app, scene, slot.pixels, air));
        slot = {};
    }
    return {};
}

// A still capture has no deadline. With both sources of change the
// tighter of the animation and camera reprojection limits wins.
static uint32_t capturePeriod(const HeightField::Shading& shading, bool animated, bool moving)
{
    const auto motion = uint32_t(shading.reflectionReprojection) + 1;
    const auto interval = uint32_t(shading.reflectionInterval);
    if (!moving)
        return animated ? interval : 0;
    return animated ? std::min(motion, interval) : motion;
}

// Apply adaptive changes at the next scheduled refresh so a threshold
// crossing cannot put both passes back in phase. A still view may have
// no future refresh (e.g. pitch changes do not move the shore camera).
static bool captureDue(const HeightField::Shading& shading, uint32_t age, bool animated, bool moved, bool resize)
{
    if (resize && (shading.waterResolution != HeightField::Shading::WaterAdaptive || (!animated && !moved)))
        return true;
    return animated && age + 1 >= uint32_t(shading.reflectionInterval);
}

Status scheduleMirror(RasterLesson& app, InstancedScene& scene, const Params& p, const mat4& stableVP,
                        const Environment* env, bool enabled, uint32_t& bottomPeriod)
{
    auto& t = scene.waterTargets;
    const auto& shading = scene.groundShading;
    t.query = false;
    t.draws = 0;
    t.action = MirrorAction::Off;
    t.gpu = enabled && scene.stats.indirect && shading.gpuWater;
    if (enabled && shading.adaptiveWater && !waterInView(scene, stableVP, app.color->extent))
    {
        t.action = MirrorAction::Outside;
        ++t.outside;
        enabled = false;
    }
    if (!enabled)
    {
        t.age = 0;
        t.valid = t.hidden = t.feedback = false;
        t.pending = {};
        scene.mirror.completed = {};
        return {};
    }

    const auto key = captureKey(scene, p, stableVP, t.gpu);
    const auto animation = captureAnimation(scene, p);
    const bool submerged = p.waterLight.z > 0.f;
    const bool reduced = submerged && quarterCapture(shading.waterResolution, t.contribution.x, t.bottomScale.quarter);
    const bool valid = shading.adaptiveWater && t.valid && t.planar && !app._cameraCut &&
                       !(env && env->refreshed) && _mirrorKey.has_value();
    const bool reset = !valid || _mirrorKey != key;
    const bool moved = valid && (_mirrorKey->frame.vp != stableVP || _mirrorKey->frame.eye != p.eye);
    const bool wasHidden = t.hidden;
    if (reset)
    {
        t.pending = {};
        t.hidden = false;
    }
    else if (!submerged && scene.waterQueries)
        EX_TRY(waterVisibility(app, scene));

    // Waves outside the capture animate in the resolve pass. Only the
    // submerged direct-light caustics require new bottom radiance.
    const bool caustics = submerged && p.waterLight.x > 0.f && p.water.z > 0.f &&
                          p.sun.y > 0.f && p.probeFrame.w != 2.f;
    const bool animated = animation != _mirrorAnimation || (caustics && _causticTime != p.water.w);
    const bool due = captureDue(shading, t.age, animated, moved, reduced != t.bottomScale.quarter);
    const bool warp = moved && !due && !wasHidden && t.age < uint32_t(shading.reflectionReprojection) &&
                      canReprojectMirror(*_mirrorKey, key);
    if (warp || (!reset && (t.hidden || (!wasHidden && !due))))
    {
        // A visibility result from another pose must not hide a newly exposed bank.
        // Underwater depth correction is folded into the interface shader.
        t.action = warp && !submerged ? MirrorAction::Reproject :
                   t.hidden ? MirrorAction::Occluded : MirrorAction::Reuse;
        if (t.hidden)
            ++t.occluded;
        else if (t.action == MirrorAction::Reuse)
            ++t.reused;
        if (submerged)
        {
            ++t.bottomReused;
            bottomPeriod = capturePeriod(shading, animated, warp);
        }
        ++t.age;
        return finishCaptureSlot(app, scene, false);
    }

    t.action = MirrorAction::Capture;
    t.valid = false;
    t.bottomScale.select(reduced, t.planar, t.planarDepth);
    _mirrorKey = key;
    _mirrorAnimation = animation;
    _causticTime = p.water.w;
    if (submerged)
        t.bottomVP = p.vp;
    if (t.gpu)
    {
        vec3 eye = p.eye;
        eye.y = 2.f * p.water.x - eye.y;
        EX_TRY(cullWater(app, scene, p, mirrorVP(submerged ? p.vp : stableVP, p.water.x), eye, false));
    }
    else
    {
        scene.mirror.completed = {};
        t.feedback = false;
    }
    return {};
}

// The shore is sampled through its original wide projection. Pitch changes
// alone do not rotate this camera. Depth correction in traceShore also
// compensates for small translations since the last actual capture.
Status scheduleShore(RasterLesson& app, InstancedScene& scene, const Params& p, const mat4& stableVP,
                       const Environment* env, bool enabled, uint32_t bottomPeriod)
{
    auto& t = scene.waterTargets;
    auto& shore = t.shore;
    const auto& shading = scene.groundShading;
    shore.draws = 0;
    shore.gpu = enabled && shading.gpuWater && scene.stats.indirect;
    if (!enabled || !waterInView(scene, stableVP, app.color->extent))
    {
        t.shoreAction = enabled ? MirrorAction::Outside : MirrorAction::Off;
        shore.valid = shore.feedback = false;
        shore.age = 0;
        scene.shore.completed = {};
        return {};
    }

    // Refracted rays near the critical angle travel almost horizontally
    // even with the camera tilted far up. Cover the shoreline in azimuth.
    const vec3 up(0, 1, 0);
    const vec3 forward = normalize(cross(up, vec3(transpose(stableVP)[0])));
    const auto projection = Math::PerspectiveNO(radians(75.f), 2.45f, .01f, 80.f);
    const auto wideVP = projection * lookAtRH(p.eye, p.eye + forward + .25f * up, up);
    const auto key = captureKey(scene, p, wideVP, shore.gpu);
    const auto animation = captureAnimation(scene, p);
    const bool animated = animation != _shoreAnimation;
    const bool reduced = quarterCapture(shading.waterResolution, t.contribution.y, t.shoreScale.quarter);
    const bool valid = shading.adaptiveWater && shore.valid && t.air && !app._cameraCut &&
                       !(env && env->refreshed) && _shoreKey.has_value();
    const bool moved = valid && key != *_shoreKey;
    const bool due = captureDue(shading, shore.age, animated, moved, reduced != t.shoreScale.quarter);
    const bool reusable = valid && !due && (!moved ||
        (shore.age < uint32_t(shading.reflectionReprojection) && canReprojectMirror(*_shoreKey, key)));

    // After a joint refresh, bring the shore forward once, never postpone a
    // required capture. The bottom age already includes this frame's reuse.
    const bool advance = reusable && shading.staggerWater && bottomPeriod >= 2 &&
                         t.age == shore.age + 1 && t.age == bottomPeriod / 2 &&
                         bottomPeriod == capturePeriod(shading, animated, moved);
    if (reusable && !advance)
    {
        t.shoreAction = MirrorAction::Reuse;
        ++shore.age;
        ++shore.reused;
        return finishCaptureSlot(app, scene, true);
    }

    if (advance)
        ++t.pacing.advanced;
    t.shoreAction = MirrorAction::Capture;
    shore.valid = false;
    t.shoreScale.select(reduced, t.air, t.airDepth);
    _shoreKey = key;
    _shoreAnimation = animation;
    t.airView.model = wideVP;
    t.airView.params = vec4(projection[2][2], projection[3][2], 0, 0);
    t.airView.mode.x = 1;
    if (shore.gpu)
        EX_TRY(cullWater(app, scene, p, wideVP, p.eye, true));
    else
    {
        scene.shore.completed = {};
        shore.feedback = false;
    }
    return {};
}

// Two separate output streams allow both culling jobs to run before rasterization.
Status captureWater(RasterLesson& app, InstancedScene& scene, Texture* lighting,
                      const Environment* env, const Params& p, const mat4& cameraVP, bool air = false)
{
    auto& targets = scene.waterTargets;
    auto& color = air ? targets.air : targets.planar;
    auto& depth = air ? targets.airDepth : targets.planarDepth;
    const bool reduced = (air ? targets.shoreScale : targets.bottomScale).quarter;
    const bool created = !color;
    const bool gpu = air ? targets.shore.gpu : targets.gpu;
    if (created)
    {
        const auto size = mirrorExtent(app.color->extent, reduced);
        EX_ASSIGN(color, app.texture(size, hdr));
        EX_ASSIGN(depth, app.texture(size, VK_FORMAT_D32_SFLOAT));
    }

    Params reflected = p;
    if (air)
    {
        reflected.vp = targets.airView.model;
        reflected.waterLight.z = 0.f;
    }
    else
    {
        reflected.eye.y = 2.f * p.water.x - p.eye.y;
        reflected.vp = mirrorVP(cameraVP, p.water.x);
    }
    reflected.climate.w = std::min(p.climate.w, 1.f);
    reflected.settings.w = 0.f;
    reflected.shafts = materialSampling(0.f, app.materialAnisotropy);

    CaptureList list;
    if (!gpu)
        EX_TRY(prepareCaptureList(app, scene, list, air ? scene.airStream : scene.waterStream, false, &reflected));
    surface.program.blend = Blend::Opaque;
    surface.program.depthWrite = true;
    const auto variant = Materials::GltfVariant::planar(bool(env));
    EX_TRY(variant.apply(surface.program, Materials::Binding::Direct));
    surface.params = reflected;
    app.select(scene.mesh);
    app.use(surface);
    app.bindings.instances = gpu ? (air ? scene.shore : scene.mirror).visible : list.stream;

    const auto background = app.background;
    app.clearColor(0, 0, 0, 0);
    EX_TRY(app.begin({color}, depth));
    app.background = background;
    SceneDrawStats draws{};
    const auto pass = air ? ScenePass::Shore : ScenePass::Reflection;
    auto captured = gpu ? drawIndirect(app, scene, lighting, draws, pass, 0, variant)
                        : drawCaptureList(app, scene, list, reflected, false, lighting, &draws.draws);
    app.end();
    if (!captured)
        return captured;
    app.sample(color);
    if (p.waterLight.z > 0.f)
    {
        auto& stats = air ? targets.shore : static_cast<InstancedScene::CaptureStats&>(targets);
        stats.reducedCaptures += uint32_t(reduced);
        stats.capturedPixels += uint64_t(color->extent.width) * color->extent.height;
    }
    if (air)
    {
        app.sample(depth);
        targets.shore.valid = true;
        targets.shore.draws = draws.draws;
        targets.shore.age = 0;
        ++targets.shore.captures;
        if (created)
            std::printf("glTF air capture | %ux%u | draws %u | %s\n", color->extent.width, color->extent.height,
                        draws.draws, !gpu ? "CPU" : scene.stats.bindless ? "GPU count" : "GPU indirect");
        return {};
    }
    if (p.waterLight.z > 0.f)
        ++targets.bottomCaptures;
    targets.draws = draws.draws;
    targets.valid = true;
    targets.age = 0;
    ++targets.captures;
    if (created)
        std::printf("glTF planar water | %ux%u | draws %u | %s %zu | level %.3f | %s\n",
                    targets.planar->extent.width, targets.planar->extent.height, targets.draws,
                    targets.gpu ? "candidates" : "instances",
                    targets.gpu ? scene.gpu.candidateCount : list.transforms.size(), p.water.x,
                    !targets.gpu ? "CPU" : scene.stats.bindless ? "GPU count" : "GPU indirect");
    return {};
}

static Status drawWaterParticles(RasterLesson& app, const Inputs& inputs, vec2 matter, VkExtent2D extent, vec2 jitter)
{
    Program motes{"BistroWaterParticles.vert", "BistroWaterParticles.frag"};
    motes.blend = Blend::Add;
    motes.depthWrite = false;
    Push push{};
    push.color = vec4(matter, 1.f / extent.width, 1.f / extent.height);
    push.params = vec4(jitter, 0, 0);
    return app.draw(motes, inputs, push, 6, std::max(1u, uint32_t(32768.f * matter.x)));
}

// Read opaque HDR before both the refracted snapshot and the undistorted
// BLEND fallback. Never feed this view-dependent result into the mirror cache.
static Status scatterWater(RasterLesson& app, InstancedScene& scene, Texture* depth,
                             Texture* lighting, const Environment* env, Params p, vec2 matter, bool temporal,
                             float waterline)
{
    auto& t = scene.waterTargets;
    auto& target = t.scattered;
    if (!target)
        EX_ASSIGN(target, app.texture(app.color->extent, hdr));
    app.sampleTogether({app.result, depth, lighting});
    Inputs inputs{.textures = {app.result, depth, lighting}};
    Push air{};
    const char* shader = "BistroWaterScatter.frag";
    if (p.waterLight.z > 0.f)
    {
        if (t.shoreAction == MirrorAction::Capture || t.shoreAction == MirrorAction::Reuse)
            air = t.airView;
        const bool shafts = scene.groundShading.waterShafts > 0.f && p.waterLight.w == 0.f &&
                            p.waterLight.y > 0.f && p.waterLight.z > 1.f && p.water.z > 0.f &&
                            p.sun.y > 0.f && p.probeFrame.w != 2.f;
        const float immersed = waterline > 0.f ? glm::smoothstep(0.f, .5f * waterline, p.water.x - p.eye.y) : 1.f;
        air.color = vec4(matter, shafts ? scene.groundShading.waterShafts * immersed : 0.f, 0.f);
        const bool planar = t.action == MirrorAction::Capture || t.action == MirrorAction::Reuse;
        air.mode.y = int(t.action == MirrorAction::Reuse && t.bottomVP != p.vp);
        if (planar)
            app.sample(t.planarDepth);
        inputs.groundMaps = {air.mode.x ? t.air : app.result, air.mode.x ? t.airDepth : depth};
        inputs.textures[3] = planar ? t.planar : app.result;
        inputs.textures[4] = planar ? t.planarDepth : depth;
        p.waterOptics.w = planar ? mirrorScale : 0.f;
        shader = "BistroUnderwater.frag";
        if (env)
        {
            const bool clouds = env->cloudy() && env->clouds.visible && env->clouds.layer;
            inputs.textures[5] = clouds ? env->clouds.layer : app.result;
            inputs.cube = env->source;
            p.waterOptics.z = float(clouds);
            shader = "BistroUnderwaterIBL.frag";
        }
        struct UnderwaterParams
        {
            Params frame;
            mat4 bottomVP;
        } data{p, t.bottomVP};
        EX_ASSIGN(inputs.constants, app.writeUniforms(&data, sizeof(data)));

        // Binding 15 is a nearest-sampled image. Keep a valid descriptor
        // even when the underwater resolve skips its bilateral lookup.
        inputs.localDepth = depth;
        if (shafts)
        {
            if (!t.shafts)
                EX_ASSIGN(t.shafts, app.texture(mirrorExtent(app.color->extent, false), hdr));
            Inputs rays{.textures = {depth, lighting}, .constants = inputs.constants};
            EX_TRY(app.begin({t.shafts}));
            auto integrated = app.fullscreen("BistroWaterShafts.frag", rays, air);
            app.end();
            if (!integrated)
                return integrated;
            app.sample(t.shafts);
            inputs.localDepth = t.shafts;
        }
    }
    else
        EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
    EX_TRY(app.begin({target}));
    auto drawn = app.fullscreen(shader, inputs, air);
    if (drawn && !temporal && matter.x > 0.f)
        drawn = drawWaterParticles(app, inputs, matter, target->extent, vec2(0.f));
    app.end();
    if (!drawn)
        return drawn;
    app.result = target;
    return {};
}

// Keep the dry HDR view and its coverage until the lens has crossed the
// interface. The split is resolved before the transparent lake and TAA.
static Status resolveWaterline(RasterLesson& app, InstancedScene& scene, Texture* opaque,
                                 Texture* depth, const Params& p, float radius)
{
    auto& target = scene.waterTargets.waterline;
    if (!target)
        EX_ASSIGN(target, app.texture(app.color->extent, hdr));
    app.sampleTogether({app.result, depth});
    Inputs inputs{.textures = {opaque, depth, app.result}};
    EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
    Push lens{};
    lens.color = vec4(radius, scene.groundShading.underwaterIOR, p.waterOptics.y, 0.f);
    EX_TRY(app.begin({target}));
    auto drawn = app.fullscreen("BistroWaterline.frag", inputs, lens);
    app.end();
    if (!drawn)
        return drawn;
    app.result = target;
    return {};
}

static Status prepareWaterOptics(RasterLesson& app, InstancedScene& scene, Texture* depth,
                                   const Environment* env, Params& p)
{
    auto& targets = scene.waterTargets;
    const auto extent = app.color->extent;
    const bool reflectedClouds = p.waterOptics.x > 0.f && env && env->cloudy() && env->clouds.visible;
    if (!scene.groundShading.planarWater || p.waterOptics.y > 0.f)
    {
        if (!targets.snapshot)
        {
            EX_ASSIGN(targets.snapshot, app.texture(extent, hdr));
            std::printf("glTF water optics | snapshot %ux%u | reflection %.2f | refraction %.2f | clouds %d\n",
                        extent.width, extent.height, p.waterOptics.x, p.waterOptics.y, int(reflectedClouds));
        }
        app.sampleTogether({app.result, depth});
        Inputs inputs{.textures = {app.result, depth}};
        EX_ASSIGN(inputs.constants, app.writeUniforms(&p, sizeof(p)));
        EX_TRY(app.begin({targets.snapshot}));
        auto copied = app.fullscreen("BistroWaterSnapshot.frag", inputs);
        app.end();
        if (!copied)
            return copied;
        app.sample(targets.snapshot);
    }

    if (reflectedClouds)
    {
        if (!targets.clouds)
        {
            const VkExtent2D quarter{(extent.width + 3) / 4, (extent.height + 3) / 4};
            EX_ASSIGN(targets.clouds, app.texture(quarter, hdr));
        }
        // Sky is normally added after TAA. Trace the same moving cloud field
        // from the virtual eye below the plane, including off-screen directions.
        Params reflected = p;
        reflected.eye.y = 2.f * p.water.x - p.eye.y;
        reflected.inverseVP = waterMirror(p.water.x) * inverse(p.vp);
        reflected.clouds = env->clouds.parameters();
        reflected.weather = vec4(0.f);
        EX_TRY(drawCloudLayer(app, reflected, env->clouds.noise, targets.clouds));
        p.waterOptics.z = 1.f;
    }
    return {};
}

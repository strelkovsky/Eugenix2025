#include "Engine/Render/RenderQueue.h"
#include "SandboxCommon/Scenes/ColorBlending.h"
#include "SandboxCommon/Scenes/Deferred.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/Scenes/SceneInstances.h"
#include "SandboxCommon/Simulation/Indirect.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <limits>
#include <string_view>

namespace
{
    using namespace Eugenix;
    using namespace Eugenix::Render;
    namespace Blending = Sandbox::Scenes::Blending;

    int failures{};

    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    RenderItem item(int id, RenderLayer layer, uint32_t pipeline, uint32_t material, uint32_t mesh, float x)
    {
        return {layer,
                pipeline,
                material,
                mesh,
                glm::translate(glm::mat4(1), glm::vec3(x, 0, 0)),
                glm::vec4(float(id), 0, 0, 1)};
    }

    template <std::size_t N>
    void expect(RenderQueue& queue, const std::array<int, N>& ids, const char* message,
                TransparentOrder order = TransparentOrder::BackToFront)
    {
        std::size_t i = 0;
        for (const auto& entry : queue.Sorted(order))
        {
            check(i < ids.size() && entry.color.x == ids[i], message);
            ++i;
        }
        check(i == ids.size(), "Every submitted item must survive sorting");
    }

    void checkOrdering()
    {
        constexpr auto opaque = RenderLayer::Opaque;
        constexpr auto alpha = RenderLayer::Transparent;
        RenderQueue queue;
        queue.Begin({1, 0, 0});
        check(queue.Sorted().empty(), "Empty queue");

        queue.Submit(item(0, alpha, 0, 0, 0, 2));
        queue.Submit(item(1, opaque, 2, 0, 0, 1));
        queue.Submit(item(2, opaque, 1, 1, 0, 1));
        queue.Submit(item(3, alpha, 9, 8, 7, 5));
        queue.Submit(item(4, opaque, 1, 0, 1, 1));
        queue.Submit(item(5, opaque, 1, 0, 0, 5));
        queue.Submit(item(6, opaque, 1, 0, 0, 3));
        queue.Submit(item(7, alpha, 0, 0, 0, -3));
        queue.Submit(item(8, opaque, 1, 0, 0, -1));

        const std::array sorted{6, 8, 5, 4, 2, 1, 3, 7, 0};
        expect(queue, sorted, "Opaque state groups, front to back, then transparent back to front");
        expect(queue, std::array{6, 8, 5, 4, 2, 1, 0, 3, 7}, "Restore transparent submission order",
               TransparentOrder::Submission);
        expect(queue, sorted, "Sorting again preserves ties");

        queue.Begin({0, 0, 0});
        queue.Submit(item(1, alpha, 1, 2, 3, 10), {0, 0, 1});
        queue.Submit(item(2, alpha, 1, 2, 3, 2));
        queue.Submit(item(3, alpha, 1, 2, 3, 0), {std::numeric_limits<float>::quiet_NaN(), 0, 0});
        expect(queue, std::array{2, 1, 3}, "Reset, explicit sort origin and non-finite fallback");
        queue.Begin({0, 0, 5});
        queue.Submit(item(1, alpha, 1, 2, 3, 10), {0, 0, 1});
        queue.Submit(item(2, alpha, 1, 2, 3, 2), {0, 0, 2});
        expect(queue, std::array{1, 2}, "Camera position is refreshed each frame");
    }

    void checkStats()
    {
        constexpr auto opaque = RenderLayer::Opaque;
        constexpr auto alpha = RenderLayer::Transparent;
        RenderQueue queue;
        RenderQueueStats stats;
        queue.Begin({});
        check(queue.Sorted(stats).empty() && stats.queues == 1 && !stats.submitted.meshes &&
                  !stats.ordered.meshes && stats.sortUs == 0,
              "Empty pass adds no runs or sort cost");

        queue.Submit(item(0, opaque, 1, 2, 3, 1));
        queue.Submit(item(1, opaque, 0, 0, 0, 2));
        queue.Submit(item(2, opaque, 1, 2, 3, 3));
        const auto sorted = queue.Sorted(stats);
        check(sorted.front().color.x == 1 && stats.moved == 2 && stats.opaque == 3 && !stats.transparent,
              "Moved counts changed slots, not sort swaps");
        check(stats.submitted.pipelines == 3 && stats.submitted.materials == 3 &&
                  stats.submitted.meshes == 3 && stats.ordered.pipelines == 2 &&
                  stats.ordered.materials == 2 && stats.ordered.meshes == 2,
              "Count each consecutive resource ID independently");

        RenderQueueStats off{.sortOpaque = false};
        const auto original = queue.Sorted(off);
        check(original[0].color.x == 0 && original[1].color.x == 1 && off.ordered.meshes == 3 && !off.moved &&
                  off.sortUs == 0,
              "Bypass restores original order even after sorting");

        queue.Begin({});
        queue.Submit(item(0, opaque, 1, 2, 3, 0));
        check(queue.Sorted(stats).size() == 1 && stats.queues == 3 && stats.opaque == 4 &&
                  stats.ordered.pipelines == 3 && stats.submitted.meshes == 4 && stats.moved == 2,
              "Passes cannot merge identical first and last IDs");

        queue.Begin({});
        queue.Submit(item(0, alpha, 2, 0, 0, 1));
        queue.Submit(item(1, opaque, 1, 0, 0, 0));
        queue.Submit(item(2, opaque, 0, 0, 0, 0));
        queue.Submit(item(3, alpha, 2, 0, 0, 3));
        off = {.sortOpaque = false};
        const auto mixed = queue.Sorted(off);
        check(mixed[0].color.x == 1 && mixed[1].color.x == 2 && mixed[2].color.x == 3 &&
                  mixed[3].color.x == 0 && off.transparent == 2 && off.opaque == 2 &&
                  off.ordered.materials == 1 && off.ordered.meshes == 1 && off.ordered.pipelines == 3,
              "F6 preserves layer order and alpha depth sorting");
        const auto unsortedAlpha = queue.Sorted(off, TransparentOrder::Submission);
        check(unsortedAlpha[2].color.x == 0 && unsortedAlpha[3].color.x == 3,
              "Independent transparent ordering with opaque sorting disabled");
    }

    void checkBatches()
    {
        constexpr auto opaque = RenderLayer::Opaque;
        constexpr auto alpha = RenderLayer::Transparent;
        RenderQueue queue;
        RenderQueueStats stats;
        queue.Begin({});
        check(queue.Batches(stats).empty() && !stats.ordered.batches && !stats.largestBatch,
              "Empty queue produces no batches");

        queue.Submit(item(0, opaque, 0, 0, 0, 2));
        queue.Submit(item(1, opaque, 1, 0, 0, 1));
        queue.Submit(item(2, opaque, 0, 0, 0, 1));
        queue.Submit(item(3, opaque, 0, 1, 0, 1));
        queue.Submit(item(4, opaque, 0, 1, 1, 1));
        queue.Submit(item(5, alpha, 1, 0, 0, 1));
        queue.Submit(item(6, alpha, 1, 0, 0, 3));

        constexpr std::array expected{2, 0, 3, 4, 1, 6, 5};
        std::size_t groups = 0, items = 0;
        for (const auto batch : queue.Batches(stats))
        {
            check(batch.size() == (groups == 0 ? 2 : 1), "Split on any ID change or transparent item");
            for (const auto& entry : batch)
            {
                check(items < expected.size() && entry.color.x == expected[items], "Preserve sorted order");
                ++items;
            }
            ++groups;
        }
        check(items == expected.size() && groups == 6 && stats.submitted.batches == 7 &&
                  stats.ordered.batches == groups && stats.largestBatch == 2 &&
                  stats.potentialDrawSavings == 1,
              "Only one adjacent pair can be instanced");

        RenderQueueStats off{.sortOpaque = false};
        items = 0;
        for (const auto batch : queue.Batches(off, TransparentOrder::Submission))
        {
            check(batch.size() == 1 && batch.front().color.x == items,
                  "No regrouping across intervening items");
            ++items;
        }
        check(items == 7 && off.ordered.batches == 7 && !off.potentialDrawSavings,
              "Disabling both sorts restores submission order");

        queue.Begin({});
        auto single = item(1, opaque, 1, 0, 0, 0);
        single.batchable = false;
        queue.Submit(item(0, opaque, 1, 0, 0, 0));
        queue.Submit(single);
        queue.Submit(item(2, opaque, 1, 0, 0, 0));
        check(std::ranges::distance(queue.Batches(stats)) == 3 && stats.ordered.batches == 9 &&
                  stats.largestBatch == 2 && stats.potentialDrawSavings == 1,
              "Opt-out isolates both neighbors and independent passes accumulate");
    }

    void checkScene()
    {
        std::array<Sandbox::Light, 3> lights{};
        lights[0].type = Sandbox::LightType::Directional;
        lights[1].type = Sandbox::LightType::Point;
        lights[1].position = {2, 1, 3};
        lights[1].diffuse = {0.5f, 0.25f, 1};
        lights[2].type = Sandbox::LightType::Spot;

        RenderQueue queue;
        Blending::BuildQueue(queue, {0, 0, 4}, 0.5f, lights);
        const auto sorted = queue.Sorted();
        check(sorted.size() == 18, "Ten cubes, a suit, a floor, one point light and five windows");
        if (sorted.size() != 18)
            return;
        check(sorted[10].mesh == Blending::Nanosuit && sorted[11].mesh == Blending::Floor,
              "Opaque model and floor");
        check(sorted[12].pipeline == Blending::Unlit && sorted[12].color == glm::vec4(lights[1].diffuse, 1),
              "Lamp color and pipeline");
        constexpr std::array<std::size_t, 5> order{3, 0, 4, 1, 2};
        for (std::size_t i = 0; i < order.size(); ++i)
        {
            const auto& pane = sorted[13 + i];
            check(pane.layer == RenderLayer::Transparent && pane.mesh == Blending::Pane,
                  "All windows follow opaque geometry");
            const auto left = glm::vec3(pane.model * glm::vec4(-1, 0, 0, 1));
            check(glm::distance(left, Blending::windows[order[i]]) < 1e-5f, "Window transform and order");
        }

        const auto original = queue.Sorted(TransparentOrder::Submission);
        for (std::size_t i = 0; i < Blending::windows.size(); ++i)
            check(original[13 + i].model[3].z == Blending::windows[i].z, "Sort toggle");

        Blending::BuildQueue(queue, {0, 0, -4}, 0.5f, {});
        const auto reversed = queue.Sorted();
        check(reversed.size() == 17 && reversed.back().model[3].z == -2.3f,
              "Camera behind panes and no marker lights");
    }

    float distanceSquared(const glm::mat4& model, glm::vec3 eye)
    {
        const auto offset = glm::vec3(model[3]) - eye;
        return glm::dot(offset, offset);
    }

    void checkDeferred()
    {
        namespace Scenes = Sandbox::Scenes;
        RenderQueue queue;
        for (const float orangeAngle : {-0.7f, -1.0f})
        {
            const auto objects = Scenes::DeferredScene(1.0f, orangeAngle);
            const glm::vec3 eye(0, 3.5f, 9);
            Scenes::QueueDeferredScene(queue, eye, 1.0f, orangeAngle);
            const auto sorted = queue.Sorted();
            check(sorted.size() == objects.size(), "Deferred geometry count");
            float last = -1;
            for (const auto& entry : sorted)
            {
                const float distance = distanceSquared(entry.model, eye);
                check(distance >= last && entry.layer == RenderLayer::Opaque, "Deferred front to back");
                last = distance;
            }
            for (const auto& object : objects)
            {
                const auto matches = std::ranges::count_if(
                    sorted, [&](const RenderItem& entry)
                    { return entry.model == object.model && entry.color == glm::vec4(object.color, 1); });
                check(matches == 1, "Deferred tint stays with its transform");
            }
        }
    }

    void checkPBR()
    {
        namespace Scenes = Sandbox::Scenes;
        const auto& grid = Scenes::PBRGrid();
        RenderQueue queue;
        for (float x : {-10.0f, 10.0f})
        {
            const glm::vec3 eye(x, 0, 22);
            Scenes::QueuePBRGrid(queue, eye);
            const auto sorted = queue.Sorted();
            check(sorted.size() == 49, "All PBR spheres");
            std::array<bool, 49> seen{};
            int groups = 0;
            float lastDistance = -1;
            float metallic = -1;
            for (const auto& entry : sorted)
            {
                if (entry.dataIndex >= grid.size() || entry.dataIndex >= seen.size())
                {
                    check(false, "PBR data index in range");
                    return;
                }
                const auto& sphere = grid[entry.dataIndex];
                check(!seen[entry.dataIndex] && sphere.model == entry.model, "Sphere retains its material");
                seen[entry.dataIndex] = true;
                if (sphere.metallic != metallic)
                {
                    ++groups;
                    metallic = sphere.metallic;
                    lastDistance = -1;
                }
                const float distance = distanceSquared(entry.model, eye);
                check(entry.material == entry.dataIndex / 7 && distance >= lastDistance,
                      "PBR order within a metallic row");
                lastDistance = distance;
            }
            check(groups == 7, "One material group per PBR row");
            RenderQueueStats stats;
            for (const auto batch : queue.Batches(stats))
            {
                check(batch.size() == 7, "One complete PBR row");
                for (const auto& sphere : batch)
                    check(sphere.material == batch.front().material &&
                              sphere.dataIndex / 7 == sphere.material,
                          "Per-instance roughness index stays in its material row");
            }
            check(stats.ordered.batches == 7 && stats.potentialDrawSavings == 42, "PBR instancing estimate");
        }
    }

    void checkInstances()
    {
        using namespace Sandbox::Scenes;
        RenderQueue queue;
        RenderQueueStats stats;
        std::array<SceneInstance, instanceCapacity> instances;
        QueueDeferredScene(queue, {0, 3.5f, 9}, 1, -1);
        for (const auto batch : queue.Batches(stats))
        {
            check(batch.size() == 4 && PackInstances(batch, InstanceLayout::Deferred, instances),
                  "One instanced G-buffer draw");
            for (std::size_t i = 0; i < batch.size(); ++i)
                check(instances[i].model == batch[i].model && instances[i].attributes == batch[i].color,
                      "Deferred tint stays with its transform");
        }

        for (bool sort : {false, true})
        {
            stats = {.sortOpaque = sort};
            QueuePBRGrid(queue, {8, 0, 22});
            std::size_t first = 0;
            for (const auto batch : queue.Batches(stats))
            {
                auto remaining = std::span(instances).subspan(first);
                check(PackInstances(batch, InstanceLayout::PBR, remaining), "PBR batch fits");
                for (std::size_t i = 0; i < batch.size(); ++i)
                {
                    const auto& sphere = PBRGrid()[batch[i].dataIndex];
                    const auto& value = instances[first + i];
                    check(value.model == sphere.model && value.attributes.x == sphere.metallic &&
                              value.attributes.y == sphere.roughness,
                          "Preserve PBR data at base instance");
                }
                first += batch.size();
                ++stats.instancedDraws;
                stats.instancedItems += batch.size();
            }
            check(first == 49 && stats.instancedDraws == 7 && stats.savedDraws() == 42 &&
                      stats.savedDraws() == stats.potentialDrawSavings,
                  "PBR draw savings with either sort mode");
        }

        const auto first = instances.front();
        QueueDeferredScene(queue, {}, 1, -1);
        for (const auto batch : queue.Batches())
            check(!PackInstances(batch, InstanceLayout::Deferred, std::span(instances).first(3)) &&
                      instances.front().model == first.model,
                  "No partial writes on overflow");

        queue.Begin({});
        queue.Submit({});
        for (const auto batch : queue.Batches())
            check(!PackInstances(batch, InstanceLayout::Deferred, instances), "Single direct draw");
    }

    void checkCulling()
    {
        using namespace Sandbox::Scenes;
        const QueueFrustum clipped{glm::mat4(1), Math::Frustum::NearNO, true};
        RenderQueue queue;
        RenderQueueStats stats;
        QueuePBRGrid(queue, {}, clipped);
        const auto center = queue.Sorted(stats);
        check(center.size() == 1 && center.front().dataIndex == 24 && stats.tested == 49 &&
                  stats.culled == 48 && stats.opaque == 1 && stats.largestBatch == 1 &&
                  stats.potentialDrawSavings == 0,
              "Cull before sorting and grouping PBR");

        QueuePBRGrid(queue, {}, {glm::mat4(1), Math::Frustum::NearNO, false});
        check(queue.Sorted(stats).size() == 49 && stats.tested == 49 && stats.culled == 48 &&
                  stats.opaque == 50 && stats.queues == 2,
              "Reset frustum on Begin and sum across passes");

        stats = {};
        Blending::BuildQueue(queue, {0, 0, 4}, 0, {}, clipped);
        const auto items = queue.Sorted(stats);
        check(
            stats.tested == 16 && stats.tested + 1 == stats.culled + items.size() &&
                std::ranges::any_of(items, [](const auto& item) { return item.mesh == Blending::Nanosuit; }),
            "Keep unbounded model and count only tested objects");
        check(stats.transparent == 3 && items.size() >= 3 && items[items.size() - 3].model[3].z == -.48f &&
                  items[items.size() - 2].model[3].z == -.6f && items.back().model[3].z == .7f,
              "Surviving panes use original sort origins");

        // The suit is scaled by 0.1 in the scene. Its local-space box is tested as one object.
        for (const float x : {10.f, 15.f})
        {
            stats = {};
            const auto suit =
                Geometry::ComputeBounds(std::array{glm::vec3(x - 1, 0, 0), glm::vec3(x + 1, 2, 0)});
            Blending::BuildQueue(queue, {0, 0, 4}, 0, {}, clipped, suit);
            const auto visible = queue.Sorted(stats);
            const auto parts = std::ranges::count_if(
                visible, [](const auto& item) { return item.mesh == Blending::Nanosuit && !item.batchable; });
            check(stats.tested == 17 && stats.culled + visible.size() == 17 && parts == (x == 10.f ? 1 : 0),
                  "Cull complete model after applying its transform");
        }

        namespace Indirect = Sandbox::Simulation::Indirect;
        Indirect::DrawBatch reference, batch;
        const auto vp = glm::scale(glm::mat4(1), glm::vec3(.2f));
        for (bool sort : {false, true})
        {
            RenderQueueStats all{.sortOpaque = sort};
            reference.Build({}, 0.f, 73, &all);
            for (bool multi : {false, true})
            {
                RenderQueueStats visible{.sortOpaque = sort};
                batch.Build({}, 0.f, 73, &visible, multi, {vp, Math::Frustum::NearNO, true});
                check(batch.count > 0 && batch.count < 73 && visible.tested == 73 &&
                          batch.count + visible.culled == 73 && visible.opaque == std::size_t(batch.count),
                      "Compact only the requested prefix");
                int source = 0;
                for (int i = 0; i < batch.count; ++i)
                {
                    while (source < reference.count &&
                           reference.objects[source].model != batch.objects[i].model)
                        ++source;
                    check(source < reference.count &&
                              batch.commands[i].count == reference.commands[source].count &&
                              batch.objects[i].color == reference.objects[source].color,
                          "Draw ID still matches the packed mesh and color");
                    ++source;
                }
            }
        }

        stats = {};
        const auto away = glm::translate(glm::mat4(1), glm::vec3(100, 0, 0));
        batch.Build({}, 0.f, 100, &stats, true, {away, Math::Frustum::NearNO, true});
        check(!batch.count && stats.tested == 100 && stats.culled == 100 && !stats.ordered.batches &&
                  !stats.opaque && !stats.potentialDrawSavings,
              "Fully culled frame clears previous commands");
    }

    void checkVisibilityOverlay()
    {
        QueueDebug debug;
        RenderQueue queue;
        using namespace Math::Frustum;
        using Depth = Debug::DrawList::Depth;
        const glm::mat4 first(1);
        const auto moved = glm::translate(first, glm::vec3(-4, 0, 0));
        const auto submit = [&](const glm::mat4& vp, bool cull, float nearClip)
        {
            queue.Begin({}, 2, QueueSubmission::Direct, {vp, nearClip, cull, &debug});
            const Math::BoundingBox box{{}, glm::vec3(.25f)};
            queue.SubmitBounded({.mesh = 1}, box);
            queue.SubmitBounded({.mesh = 2, .model = glm::translate(first, glm::vec3(4, 0, 0))}, box);
        };

        submit(first, true, NearNO);
        check(!debug.lines.LineCount(), "Disabled inspector does not generate geometry");

        debug.enabled = debug.freeze = true;
        submit(first, true, NearNO);
        submit(moved, true, NearNO);
        RenderQueueStats stats;
        auto items = queue.Sorted(stats);
        const auto lines = debug.lines.Vertices(Depth::Overlay);
        check(items.size() == 1 && items.front().mesh == 1 && stats.culled == 1 && debug.display == moved,
              "Freeze keeps the culling camera independent of the display camera");
        check(lines.size() == 72 && lines[0].color == Debug::Color::Yellow &&
                  lines[24].color == Debug::Color::Green && lines[48].color == Debug::Color::Red,
              "One frustum and both accepted and rejected boxes, without stale lines");

        debug.frustum = false;
        submit(moved, false, NearNO);
        stats = {};
        check(queue.Sorted(stats).size() == 2 && !stats.tested && !stats.culled &&
                  debug.lines.LineCount() == 24 &&
                  debug.lines.Vertices(Depth::Overlay).back().color == Debug::Color::Red,
              "Preview outside objects without rejecting them or changing F10 counters");

        debug.freeze = false;
        debug.boxes = false;
        submit(moved, true, NearZO);
        const auto live = queue.Sorted();
        check(live.size() == 1 && live.front().mesh == 2 && !debug.lines.LineCount(),
              "Resume live culling and hide boxes");
        debug.freeze = true;
        Sandbox::Scenes::QueuePBRGrid(queue, {}, {first, NearNO, true, &debug});
        Debug::DrawList reference;
        reference.Sphere({}, 1, Debug::Color::White);
        check(debug.lines.LineCount() == 49 * reference.LineCount(), "Draw all spheres before rejection");
        debug.spheres = false;
        Sandbox::Scenes::QueuePBRGrid(queue, {}, {first, NearNO, true, &debug});
        check(!debug.lines.LineCount(), "Hide spheres");
        debug.Close();
        submit(moved, true, NearNO);
        const auto closed = queue.Sorted();
        check(!debug.enabled && !debug.freeze && closed.size() == 1 && closed.front().mesh == 2,
              "Closing the inspector releases the frozen camera");
    }

    void checkIndirect()
    {
        namespace Indirect = Sandbox::Simulation::Indirect;
        Indirect::DrawBatch batch;
        for (int requested : {100, 17, 1, 0, 99, 2, 101, -1})
        {
            constexpr float time = 0.75f;
            const glm::vec3 eye(0, 13, 23);
            RenderQueueStats stats;
            batch.Build(eye, time, requested, &stats);
            check(stats.submitted.meshes == std::size_t(batch.count) &&
                      stats.ordered.meshes == std::size_t(std::min(batch.count, 2)),
                  "Indirect mesh runs collapse to at most two");
            const int count = std::clamp(requested, 0, Indirect::maxDraws);
            check(batch.count == count, "Active indirect prefix");
            check(stats.ordered.batches == std::size_t(std::min(count, 2)) &&
                      stats.largestBatch == std::size_t((count + 1) / 2) &&
                      stats.potentialDrawSavings == std::size_t(count) - stats.ordered.batches,
                  "Only active direct draws contribute to the estimate");
            RenderQueueStats indirect;
            batch.Build(eye, time, requested, &indirect, true);
            check(indirect.ordered.batches == stats.ordered.batches && !indirect.potentialDrawSavings,
                  "Multi-draw already issues a single API call");
            std::array<bool, Indirect::maxDraws> seen{};
            float lastDistance = -1;
            for (int slot = 0; slot < count; ++slot)
            {
                const auto& command = batch.commands[slot];
                const auto& object = batch.objects[slot];
                int source = 0;
                while (source < count && Indirect::ObjectAt(source, time).model != object.model)
                    ++source;
                if (source == count)
                {
                    check(false, "Only requested source cells are drawn");
                    return;
                }
                check(!seen[source] && object.color == Indirect::ObjectAt(source, time).color,
                      "Indirect color and transform stay together");
                seen[source] = true;

                const bool cube = source % 2 == 0;
                check(cube == (slot < (count + 1) / 2), "Cubes followed by pyramids");
                check(command.count == (cube ? 36u : 18u) && command.firstIndex == (cube ? 0u : 36u) &&
                          command.baseVertex == (cube ? 0 : 8) && command.instanceCount == 1 &&
                          command.baseInstance == 0,
                      "Direct and indirect slots address the matching mesh");
                if (slot == (count + 1) / 2)
                    lastDistance = -1;
                const float distance = distanceSquared(object.model, eye);
                check(distance >= lastDistance, "Front to back within each indirect mesh");
                lastDistance = distance;
            }

            RenderQueueStats off{.sortOpaque = false};
            batch.Build(eye, time, requested, &off);
            check(off.ordered.meshes == stats.submitted.meshes && off.moved == 0 &&
                      off.ordered.batches == std::size_t(count) && !off.potentialDrawSavings,
                  "Indirect baseline");
            for (int i = 0; i < count; ++i)
                check(batch.commands[i].count == (i % 2 == 0 ? 36u : 18u) &&
                          batch.objects[i].model == Indirect::ObjectAt(i, time).model,
                      "Unsorted indirect draws match the original grid");
        }
    }

    // Rebuild every frame. Sorting an already sorted vector would measure a different workload.
    void benchmark(const char* name, auto build)
    {
        for (bool enabled : {false, true})
        {
            constexpr int warmup = 100;
            std::array<double, 5000> times{};
            RenderQueueStats stats;
            for (int i = -warmup; i < int(times.size()); ++i)
            {
                stats = {.sortOpaque = enabled};
                build(stats);
                if (i >= 0)
                    times[i] = stats.sortUs;
            }

            std::ranges::sort(times);
            const auto& a = stats.submitted;
            const auto& b = stats.ordered;
            std::printf("%-10s %-3s  sort us p50 %.2f p95 %.2f  pipeline %zu->%zu  material %zu->%zu  mesh "
                        "%zu->%zu  batches %zu->%zu  largest %zu  potential savings %zu\n",
                        name, enabled ? "on" : "off", times[times.size() / 2], times[times.size() * 95 / 100],
                        a.pipelines, b.pipelines, a.materials, b.materials, a.meshes, b.meshes, a.batches,
                        b.batches, stats.largestBatch, stats.potentialDrawSavings);
        }
    }

    void benchmarkScenes()
    {
        RenderQueue queue;
        benchmark("Deferred",
                  [&](RenderQueueStats& stats)
                  {
                      Sandbox::Scenes::QueueDeferredScene(queue, {0, 3.5f, 9}, 1, -1);
                      (void)queue.Sorted(stats);
                  });
        benchmark("PBR",
                  [&](RenderQueueStats& stats)
                  {
                      Sandbox::Scenes::QueuePBRGrid(queue, {0, 0, 22});
                      (void)queue.Sorted(stats);
                  });
        Sandbox::Simulation::Indirect::DrawBatch batch;
        benchmark("Indirect", [&](RenderQueueStats& stats) { batch.Build({0, 13, 23}, 0.75f, 100, &stats); });

        std::array<Sandbox::Light, 4> lights{};
        for (auto& light : lights)
            light.type = Sandbox::LightType::Point;
        benchmark("Blending",
                  [&](RenderQueueStats& stats)
                  {
                      Blending::BuildQueue(queue, {0, 0, 4}, 0.5f, lights);
                      (void)queue.Sorted(stats);
                  });
    }
} // namespace

int main(int argc, char** argv)
{
    checkOrdering();
    checkStats();
    checkBatches();
    checkScene();
    checkDeferred();
    checkPBR();
    checkInstances();
    checkCulling();
    checkVisibilityOverlay();
    checkIndirect();
    if (!failures && argc == 2 && std::string_view(argv[1]) == "--benchmark")
        benchmarkScenes();
    return failures == 0 ? 0 : 1;
}

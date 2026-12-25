#pragma once

#include "BloomGraph.h"
#include "CullingGraph.h"
#include "LightingGraph.h"
#include "PyramidGraph.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One graphics queue. Indices refer to typed recorder recipes, never to Vulkan handles.
    struct FrameGraph
    {
        using C = CullingGraph;
        using L = LightingGraph;
        using B = BloomGraph;
        enum class Stage
        {
            Direct, Cull, MaxDepth, Lighting, Contacts, MinDepth, SSR, GI, Air, Sky,
            Histogram, Exposure, Rain, Bloom, Composite, Velocity, Resolve, Focus, Blur, Drops
        };

        struct Op
        {
            Stage stage;
            size_t index{};
        };

        using Compiler = RenderGraphCompiler<Op>;
        using Plan = Compiler::Plan;
        using Version = Compiler::Version;
        using Kind = Compiler::Kind;
        using Scope = Compiler::BufferScope;
        using Pass = Compiler::Pass;

        // Geometry publishes depth and all MRTs together. Preserve lighting and command IDs
        // so their existing pools can bind the global allocation plan directly.
        enum Image : size_t
        {
            Surface = L::Depth, Pyramid = L::Count, Atlas, Reflected, Air, Composite, Velocity,
            Resolved, Focused, Blurred, Drops, Glow
        };
        enum BufferId : size_t { Histogram = C::Count, History, Meter, BufferCount };
        static constexpr uint32_t meterWidth = 16, meterHeight = 9, meterBins = 64;
        static constexpr VkDeviceSize histogramBytes = meterWidth * meterHeight * meterBins * sizeof(uint32_t);
        struct Key
        {
            std::optional<C::Key> culling;
            C::Sizes sizes{};
            L::Key lighting{};
            Bloom bloom{};
            uint32_t levels{};
            bool spd{}, ssr{}, gi{}, sky{}, exposure{}, rain{};
            bool velocity{}, resolve{}, focus{}, blur{}, drops{}, surfaceData{};
            bool operator==(const Key&) const = default;
        };

        static const char* name(Stage stage)
        {
            constexpr const char* names[]{"Direct draw", "Culling", "Max depth", "Lighting", "Contacts", "Min depth",
                                          "SSR", "SSGI", "Atmosphere", "Sky", "Histogram", "Exposure", "Rain",
                                          "Bloom", "Composite", "Velocity", "TAA", "Depth of field", "Motion blur", "Drops"};
            static_assert(std::size(names) == size_t(Stage::Drops) + 1);
            return names[size_t(stage)];
        }

        static Result<Plan> compile(const Key& key, const C::Plan& culling, const L::Plan& lighting,
                                    const B::Plan& bloom)
        {
            Compiler graph(Glow + B::imageCount, BufferCount);
            const auto scope = [](C::Scope s) { return Scope{s.stages, s.access}; };
            const auto none = Compiler::noImage;
            Version surface{Surface, 0};
            const bool occlusion = key.culling && (key.culling->hiz || key.culling->temporal);
            if ((occlusion && !key.spd) || key.ssr)
                EX_TRY(graph.describeImage(Pyramid, key.levels, 1));

            // Max and min reductions overwrite the same mip chain. Consumers of v1
            // must finish before v2. A single-pass max reduction uses its own atlas.
            size_t reduction = 0;
            const auto pyramid = [&](Stage stage) -> Version
            {
                if (stage == Stage::MaxDepth && key.spd)
                {
                    graph.add({{stage}, {Atlas}, {surface}, true, Kind::Compute});
                    return {Atlas};
                }
                ++reduction;
                Version input = surface;
                for (uint32_t mip = 0; mip < key.levels; ++mip)
                {
                    Version output{Pyramid, reduction, {mip, 1}};
                    graph.add({{stage, mip}, output, {input}, mip + 1 == key.levels, Kind::Compute});
                    input = output;
                }
                return {Pyramid, reduction};
            };

            if (key.culling)
            {
                const auto& c = *key.culling;
                EX_TRY(graph.importBuffer(C::Groups, c.parents || c.packed ? scope(C::update) : Scope{}));
                EX_TRY(graph.importBuffer(C::Primitives, c.temporal && !c.packed ? scope(C::update) : Scope{}));
                for (const auto& b : culling.transientBuffers)
                    EX_TRY(graph.transientBuffer(b.slot, b.bytes, b.usage));
                Version depth = none;
                for (size_t i = 0; i < culling.steps.size(); ++i)
                {
                    const auto& local = culling.steps[i].pass;
                    const auto [action, stream] = local.op;
                    Pass pass{{Stage::Cull, i}, none, {}, false, Kind(local.kind), {}, local.sideEffect};
                    for (const auto& b : local.buffers)
                        pass.buffers.push_back({b.slot, b.version, scope(b.scope), b.range});
                    if (action == C::Action::Parents || (action == C::Action::Cull && depth != none))
                        pass.inputs.push_back(depth);
                    if (action == C::Action::Draw || action == C::Action::DepthDraw)
                        pass.output = {Surface, ++surface.number};
                    graph.add(std::move(pass));
                    if (action == C::Action::DepthDraw || (action == C::Action::Draw && stream == C::Stream::Early))
                        depth = pyramid(Stage::MaxDepth);
                }
            }
            else
            {
                surface.number = 1;
                graph.add({{Stage::Direct}, surface, {}});
            }

            Version scene = surface;
            if (key.lighting.shading != Shading::Forward)
            {
                EX_TRY(graph.importImage(L::Shadow));
                EX_TRY(graph.importImage(L::Previous));
                for (const auto& slot : lighting.transients)
                {
                    EX_TRY(graph.transientImage(slot.owner, slot.extent, slot.format));
                    if (slot.alias != SIZE_MAX)
                        EX_TRY(graph.transientImage(slot.alias, slot.extent, slot.format));
                }
                for (size_t i = 0; i < lighting.steps.size(); ++i)
                {
                    const auto& local = lighting.steps[i].pass;
                    scene = {local.output.image, local.output.number};
                    Pass pass{{Stage::Lighting, i}, scene, {}, local.checkpoint, Kind(local.kind)};
                    for (auto v : local.inputs)
                    {
                        const Version input = v.image <= L::Depth ? surface : Version{v.image, v.number};
                        if (pass.inputs.empty() || pass.inputs.back() != input)
                            pass.inputs.push_back(input);
                    }
                    graph.add(std::move(pass));
                }
            }
            else if (key.lighting.contacts)
            {
                scene = {L::HDR};
                graph.add({{Stage::Contacts}, scene, {surface}, true});
            }

            if (key.ssr)
            {
                const auto depth = pyramid(Stage::MinDepth);
                graph.add({{Stage::SSR}, {Reflected}, {scene, surface, depth}, true, Kind::Compute});
                scene = {Reflected};
            }
            // In-place blends preserve the prior color. In forward mode it can be part of Surface.
            const auto blend = [&](Stage stage)
            {
                ++scene.number;
                Pass pass{{stage}, scene, {}, true};
                if (scene.image != Surface)
                    pass.inputs.push_back(surface);
                else
                    surface = scene;
                graph.add(std::move(pass));
            };
            if (key.gi)
                blend(Stage::GI);
            graph.add({{Stage::Air}, {Air}, {surface}, true});
            if (key.sky)
                blend(Stage::Sky);

            // Publish the slot result to fragment shaders and to the CPU in one barrier.
            // Composite always consumes this version. The CPU still waits for the slot fence.
            const Compiler::BufferUse metered{Meter, 1, {VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | C::host.stages,
                                                        C::read.access | C::host.access}};
            if (key.exposure)
            {
                if (key.sizes.commands)
                    EX_TRY(graph.transientBuffer(Histogram, histogramBytes,
                                                 VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                                                 key.sizes.address));
                else
                    EX_TRY(graph.importBuffer(Histogram, scope(C::read)));
                EX_TRY(graph.importBuffer(History, scope(C::update)));
                graph.add({{Stage::Histogram}, none, {scene}, false, Kind::Compute, {{Histogram, 1, scope(C::write)}}});
                graph.add({{Stage::Exposure}, none, {}, true, Kind::Compute,
                           {{Histogram, 1, scope(C::read)}, {History, 1, scope(C::update)}, {Meter, 1, scope(C::write)}}});
            }
            if (key.rain)
                blend(Stage::Rain);

            Pass composite{{Stage::Composite}, {Composite}, {scene, surface, {Air}}, true};
            if (key.exposure)
                composite.buffers.push_back(metered);
            std::array<Version, B::imageCount> latest{};
            for (size_t i = 0; i < bloom.steps.size(); ++i)
            {
                const auto& local = bloom.steps[i].pass;
                Version output{Glow + local.output.image, local.output.number};
                latest[local.output.image] = output;
                Pass pass{{Stage::Bloom, i}, output, {}, local.checkpoint};
                for (auto v : local.inputs)
                    pass.inputs.push_back(v.image == B::source ? scene : Version{Glow + v.image, v.number});
                if (key.exposure && (local.op == B::Op::Down || local.op == B::Op::Lens))
                    pass.buffers.push_back(metered);
                graph.add(std::move(pass));
            }
            for (size_t i = 0; i < B::imageCount; ++i)
                if (bloom.intervals[i].exported)
                    composite.inputs.push_back(latest[i]);
            graph.add(std::move(composite));

            Version result{Composite};
            if (key.velocity)
                graph.add({{Stage::Velocity}, {Velocity}, {surface, {Composite}}, true});
            const auto post = [&](Stage stage, Image output, bool motion)
            {
                Pass pass{{stage}, {output}, {result}, true};
                if (motion)
                    pass.inputs.push_back({Velocity});
                else if (stage == Stage::Focus)
                    pass.inputs.push_back(surface);
                if (key.exposure && (stage == Stage::Focus || stage == Stage::Blur))
                    pass.buffers.push_back(metered);
                graph.add(std::move(pass));
                result = {output};
            };
            if (key.resolve)
                post(Stage::Resolve, Resolved, true);
            if (key.focus)
                post(Stage::Focus, Focused, key.velocity);
            if (key.blur)
                post(Stage::Blur, Blurred, true);
            if (key.drops)
                post(Stage::Drops, Drops, false);
            return graph.compile({result.image});
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro

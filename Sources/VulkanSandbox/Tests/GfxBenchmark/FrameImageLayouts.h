#pragma once

#include "FrameGraph.h"
#include "Render/Vulkan/GraphImageLayouts.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // Expand the frame DAG into the physical views used by the command recorders.
    // The logical Surface version represents up to four color attachments plus depth.
    struct FrameImageLayouts
    {
        using F = FrameGraph;
        using L = LightingGraph;
        using B = BloomGraph;
        using A = GraphImageLayouts::Access;
        using Stage = F::Stage;
        // The raw trace is published before temporal filtering can rotate its binding.
        static constexpr size_t trace = F::Trace;
        static constexpr size_t count = F::ImageCount;

        static const char* name(size_t slot)
        {
            constexpr const char* labels[]{"Base", "Normal", "Emission", "Depth", "Shadow", "Previous shadow",
                                           "Sun mask", "Shadow history", "Filtered shadow", "Lit", "HDR",
                                           "Depth pyramid", "Depth atlas", "SSR color", "Atmosphere", "Composite",
                                           "Velocity", "Resolved", "Focused", "Blurred", "Drops",
                                           "Bloom 0", "Bloom 1", "Bloom 2", "Bloom 3", "Bloom 4", "Bloom 5",
                                           "Bloom source", "Lens", "SSR trace", "SSR reference", "SSR history",
                                           "Previous SSR", "Previous receiver", "SSR receiver", "GI history",
                                           "Previous GI", "GTAO raw", "AO history", "Previous AO",
                                           "Previous TAA", "Display", "Display motion", "DOF packed", "DOF far",
                                           "DOF near", "Motion tiles", "Motion neighbors", "Display scratch"};
            static_assert(std::size(labels) == count);
            return labels[slot];
        }

        static Result<GraphImageLayouts::Plan> compile(const F::Key& key, const F::Plan& frame,
                                                       const CullingGraph::Plan& culling,
                                                       const L::Plan& lighting, const B::Plan& bloom)
        {
            const auto& fx = key.effects;
            const bool forward = key.lighting.shading == Shading::Forward;
            const size_t scene = key.ssr ? size_t(F::Reflected) : size_t(L::HDR);
            std::vector<GraphImageLayouts::Uses> uses(frame.steps.size());
            for (size_t i = 0; i < frame.steps.size(); ++i)
            {
                const auto& pass = frame.steps[i].pass;
                const auto [stage, index] = pass.op;
                auto& views = uses[i];
                const auto sample = [&](size_t id) { views.push_back({id, A::Sample}); };
                const auto surface = [&](A access)
                {
                    if (!forward || key.surfaceData)
                        for (auto id : {L::Base, L::Normal, L::Emission})
                            views.push_back({id, access});
                };
                const auto city = [&](bool load)
                {
                    const auto color = load ? A::LoadColor : A::Color;
                    surface(color);
                    if (forward)
                        views.push_back({key.lighting.contacts ? L::Lit : L::HDR, color});
                    views.push_back({L::Depth, load ? A::LoadDepth : A::Depth});
                };
                switch (stage)
                {
                    case Stage::Direct:
                        city(false);
                        break;
                    case Stage::Cull:
                    {
                        const auto op = culling.steps[index].pass.op;
                        if (op.action == CullingGraph::Action::DepthDraw)
                            views.push_back({L::Depth, A::Depth});
                        if (op.action == CullingGraph::Action::Draw)
                            city(op.stream == CullingGraph::Stream::Late);
                        for (const auto& input : pass.inputs)
                            sample(input.image);
                        break;
                    }
                    case Stage::MaxDepth:
                    case Stage::MinDepth:
                        if (!index)
                            sample(L::Depth);
                        views.push_back({pass.output.image, A::Reduce, pass.output.range.mip});
                        break;
                    case Stage::Lighting:
                    {
                        // Only the typed recipe has the individual attachment inputs.
                        const auto& local = lighting.steps[index];
                        for (const auto& input : local.pass.inputs)
                            sample(input.image);
                        const auto access = local.compute() ? (local.updateStorage() ? A::Update : A::Store) :
                                                             (local.load() ? A::LoadColor : A::Color);
                        views.push_back({pass.output.image, access});
                        break;
                    }
                    case Stage::Contacts:
                        surface(A::Sample);
                        sample(L::Depth);
                        sample(L::Lit);
                        views.push_back({L::HDR, A::Color});
                        break;
                    case Stage::SSRReference:
                    case Stage::SSRTrace:
                    case Stage::SSR:
                        sample(F::Pyramid);
                        surface(A::Sample);
                        sample(L::Depth);
                        sample(L::HDR);
                        views.push_back({stage == Stage::SSR ? trace : pass.output.image, A::Store});
                        break;
                    case Stage::SSRTemporal:
                        sample(F::Trace);
                        sample(F::PreviousSSR);
                        sample(F::PreviousReceiver);
                        sample(L::Depth);
                        surface(A::Sample);
                        views.push_back({F::SSRHistory, A::Store});
                        break;
                    case Stage::SSRSpatial:
                        sample(F::SSRHistory);
                        if (fx.keepTrace)
                            sample(F::Trace);
                        if (fx.reference)
                            sample(F::Reference);
                        sample(L::HDR);
                        surface(A::Sample);
                        sample(L::Depth);
                        views.push_back({F::Reflected, A::Color});
                        views.push_back({F::Receiver, A::Color});
                        break;
                    case Stage::GITrace:
                    case Stage::GI:
                        surface(A::Sample);
                        sample(L::Depth);
                        sample(L::HDR);
                        if (stage == Stage::GITrace)
                            views.push_back({F::Glow, A::Color});
                        break;
                    case Stage::GIFilter:
                        sample(F::Glow);
                        sample(L::Depth);
                        sample(L::Normal);
                        if (fx.temporalGI)
                            sample(F::PreviousGI);
                        views.push_back({pass.output.image, A::Color});
                        break;
                    case Stage::GIResolve:
                        sample(fx.temporalGI ? F::GIHistory : F::Air);
                        surface(A::Sample);
                        sample(L::Depth);
                        views.push_back({scene, pass.discard ? A::Color : A::LoadColor});
                        break;
                    case Stage::AOTrace:
                        sample(L::Depth);
                        sample(L::Normal);
                        // Sharing the Air allocation does not share its VkImage or layout.
                        views.push_back({F::AORaw, A::Color});
                        break;
                    case Stage::AOTemporal:
                        sample(F::AORaw);
                        sample(F::PreviousAO);
                        sample(L::Depth);
                        views.push_back({F::AOHistory, A::Color});
                        break;
                    case Stage::Air:
                        sample(L::Depth);
                        surface(A::Sample);
                        if (fx.gtao)
                            sample(fx.temporalAO ? F::AOHistory : F::AORaw);
                        if (fx.expanded)
                            views.push_back({F::Air, A::Color});
                        break;
                    case Stage::Sky:
                    case Stage::Rain:
                        views.push_back({scene, A::LoadColor});
                        views.push_back({L::Depth, A::LoadDepth});
                        break;
                    case Stage::Histogram:
                        sample(scene);
                        break;
                    case Stage::Bloom:
                        for (auto input : bloom.steps[index].pass.inputs)
                            sample(input.image == B::source ? scene : F::Glow + input.image);
                        views.push_back({pass.output.image, frame.steps[i].load() ? A::LoadColor : A::Color});
                        break;
                    case Stage::Composite:
                        if (key.output == F::Output::Scene || key.output == F::Output::Color)
                            sample(scene);
                        if (key.output == F::Output::Contacts)
                            sample(L::HDR);
                        if (key.output != F::Output::Scene)
                            surface(A::Sample);
                        sample(L::Depth);
                        if (key.output == F::Output::Scene || key.output == F::Output::Air)
                            sample(F::Air);
                        for (const auto& input : pass.inputs)
                            if (input.image >= F::Glow)
                                sample(input.image);
                        views.push_back({F::Composite, A::Color});
                        break;
                    default:
                        if (key.camera.expanded)
                            cameraViews(key, pass, views);
                        break;
                }
            }
            return GraphImageLayouts::compile(count, uses);
        }

        static void cameraViews(const F::Key& key, const F::Pass& pass, GraphImageLayouts::Uses& views)
        {
            const auto stage = pass.op.stage;
            const auto sample = [&](size_t slot) { views.push_back({slot, A::Sample}); };
            const auto motion = key.camera.tsr ? size_t(F::DisplayMotion) : size_t(L::HDR);
            switch (stage)
            {
                case Stage::Velocity:
                    sample(L::Depth);
                    if (key.camera.wind)
                        sample(L::Emission);
                    break;
                case Stage::MotionTest:
                    sample(L::Depth);
                    views.push_back({F::Composite, A::LoadColor});
                    views.push_back({L::HDR, A::LoadColor});
                    return;
                case Stage::Resolve:
                case Stage::Reconstruct:
                    sample(F::Composite);
                    sample(L::HDR);
                    sample(F::PreviousTAA);
                    if (key.exportMotion())
                        views.push_back({F::DisplayMotion, A::Color});
                    break;
                case Stage::FocusPrefilter:
                case Stage::Focus:
                    sample(pass.inputs.front().image);
                    sample(key.velocity ? motion : L::Depth);
                    if (stage == Stage::Focus)
                    {
                        sample(pass.inputs.back().image);
                        sample(F::NearField);
                    }
                    break;
                case Stage::Bokeh:
                    sample(pass.inputs.front().image);
                    views.push_back({F::NearField, A::Color});
                    break;
                case Stage::MotionTiles:
                    sample(motion);
                    break;
                case Stage::MotionNeighbors:
                case Stage::Drops:
                    sample(pass.inputs.front().image);
                    break;
                case Stage::Blur:
                    sample(pass.inputs.front().image);
                    sample(motion);
                    sample(pass.inputs.back().image);
                    break;
                default:
                    return;
            }
            views.push_back({pass.output.image, A::Color});
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro

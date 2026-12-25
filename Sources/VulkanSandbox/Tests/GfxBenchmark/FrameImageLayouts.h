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
        static constexpr size_t trace = F::Glow + B::imageCount;
        static constexpr size_t count = trace + 1;

        static const char* name(size_t slot)
        {
            constexpr const char* labels[]{"Base", "Normal", "Emission", "Depth", "Shadow", "Previous shadow",
                                           "Sun mask", "Shadow history", "Filtered shadow", "Lit", "HDR",
                                           "Depth pyramid", "Depth atlas", "SSR color", "Atmosphere", "Composite",
                                           "Velocity", "Resolved", "Focused", "Blurred", "Drops",
                                           "Bloom 0", "Bloom 1", "Bloom 2", "Bloom 3", "Bloom 4", "Bloom 5",
                                           "Bloom source", "Lens", "SSR trace"};
            static_assert(std::size(labels) == count);
            return labels[slot];
        }

        static Result<GraphImageLayouts::Plan> compile(const F::Key& key, const F::Plan& frame,
                                                       const CullingGraph::Plan& culling,
                                                       const L::Plan& lighting, const B::Plan& bloom)
        {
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
                    case Stage::SSR:
                        sample(F::Pyramid);
                        surface(A::Sample);
                        sample(L::Depth);
                        sample(L::HDR);
                        views.push_back({trace, A::Store});
                        break;
                    case Stage::GI:
                        surface(A::Sample);
                        sample(L::Depth);
                        sample(L::HDR);
                        break;
                    case Stage::Air:
                        sample(L::Depth);
                        surface(A::Sample);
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
                        views.push_back({pass.output.image, pass.output.number > 1 ? A::LoadColor : A::Color});
                        break;
                    case Stage::Composite:
                        sample(scene);
                        sample(L::Depth);
                        sample(F::Air);
                        for (const auto& input : pass.inputs)
                            if (input.image >= F::Glow)
                                sample(input.image);
                        views.push_back({F::Composite, A::Color});
                        break;
                    default:
                        // Compound effects publish their own scratch images and histories.
                        break;
                }
            }
            return GraphImageLayouts::compile(count, uses);
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro

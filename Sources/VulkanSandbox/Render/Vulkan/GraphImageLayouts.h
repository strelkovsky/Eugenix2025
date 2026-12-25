#pragma once

#include "ImageScope.h"
#include "Result.h"
#include <cstdint>
#include <span>
#include <vector>

namespace Eugenix::Vulkan
{
    // Lower an ordered list of actual image uses, after pass culling. An attachment group
    // must be expanded to individual slots first. Runtime layouts belong to bound textures.
    struct GraphImageLayouts
    {
        enum class Access { Sample, Color, LoadColor, Depth, LoadDepth, Store, Update, Reduce };
        struct Use
        {
            size_t slot;
            Access access;
            uint32_t mip{};
        };

        struct Barrier
        {
            size_t slot;
            VkImageLayout layout;
            bool preserve{};
            uint32_t publishMip = VK_REMAINING_MIP_LEVELS;

            // Diagnostic snapshot only. Never use it to predict a new frame's entry layout.
            VkImageLayout previous = VK_IMAGE_LAYOUT_UNDEFINED;

            bool required(VkImageLayout current) const
            {
                // Equality alone does not remove a write hazard (including GENERAL -> GENERAL).
                return layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL || current != layout;
            }
        };

        struct Boundary
        {
            std::vector<Barrier> before, after;
        };

        struct Plan
        {
            std::vector<Boundary> steps;
            size_t writes{}, reads{}, mipBarriers{}, inPlace{};
        };

        using Uses = std::vector<Use>;
        static Result<Plan> compile(size_t slots, std::span<const Uses> passes)
        {
            struct State
            {
                size_t last = SIZE_MAX;
                Access access{};
                uint32_t mip{};
            };
            std::vector<State> states(slots);
            Plan plan;
            plan.steps.resize(passes.size());
            constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            for (size_t i = 0; i < passes.size(); ++i)
            {
                auto& before = plan.steps[i].before;
                for (auto [slot, access, mip] : passes[i])
                {
                    if (slot >= slots || (mip && access != Access::Reduce))
                        return fail(ErrorKind::Initialization, "Invalid graph image slot or mip");
                    auto& state = states[slot];
                    const bool first = state.last == SIZE_MAX;
                    const bool read = access == Access::Sample;
                    if (state.last == i && !(read && state.access == Access::Sample))
                        return fail(ErrorKind::Initialization, "Conflicting graph image uses in one pass");

                    if (read)
                    {
                        // Imported images may arrive from an external recorder. Resolve their first
                        // use against the current frame binding, including history swaps and cuts.
                        if (first || state.access != Access::Sample)
                        {
                            before.push_back({slot, sampled, true});
                            ++plan.reads;
                        }
                    }
                    else if (mip)
                    {
                        if (first || state.access != Access::Reduce || state.mip != mip - 1)
                            return fail(ErrorKind::Initialization, "Missing previous mip in graph reduction");
                        before.push_back({slot, VK_IMAGE_LAYOUT_GENERAL, true, mip - 1});
                        ++plan.mipBarriers;
                    }
                    else
                    {
                        const bool color = access == Access::Color || access == Access::LoadColor;
                        const bool depth = access == Access::Depth || access == Access::LoadDepth;
                        const bool load = access == Access::LoadColor || access == Access::LoadDepth ||
                                          access == Access::Update;
                        const auto layout = color ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL :
                                            depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL :
                                                    VK_IMAGE_LAYOUT_GENERAL;
                        before.push_back({slot, layout, load});
                        ++plan.writes;
                        if (load && !first && state.access != Access::Sample)
                            ++plan.inPlace;
                    }
                    state = {i, access, mip};
                }
            }

            // An unconsumed output can still be inspected or used by an external recorder.
            // Publish at its own last writer, before any subsequent alias handoff.
            for (size_t id = 0; id < states.size(); ++id)
            {
                const auto& state = states[id];
                if (state.last != SIZE_MAX && state.access != Access::Sample)
                {
                    plan.steps[state.last].after.push_back({id, sampled, true});
                    ++plan.reads;
                }
            }
            return plan;
        }
    };
} // namespace Eugenix::Vulkan

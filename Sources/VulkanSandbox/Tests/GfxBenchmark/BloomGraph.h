#pragma once

#include "Measurement.h"
#include "Render/Vulkan/RenderGraphCompiler.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct BloomGraph
    {
        enum class Op { Classic, Down, Up, Lens };
        using Compiler = RenderGraphCompiler<Op>;
        using Plan = Compiler::Plan;
        using Version = Compiler::Version;

        static constexpr size_t classicLevels = 4, levels = 6;
        static constexpr size_t source = levels, lens = levels + 1, imageCount = levels + 2;

        static Result<Plan> compile(Bloom mode)
        {
            Compiler graph(imageCount);
            EX_TRY(graph.importImage(source));
            const bool classic = mode == Bloom::Classic;
            const size_t count = classic ? classicLevels : levels;
            for (size_t i = 0; i < count; ++i)
            {
                const Version input = i ? Version{i - 1} : Version{source, 0};
                graph.add({classic ? Op::Classic : Op::Down, {i}, {input}, classic && i + 1 == count});
            }
            if (classic)
                return graph.compile({1, 2, 3});

            // Describe the optional consumer before its producers. Only Lens exports it.
            graph.add({Op::Lens, {lens}, {{0}, {1, 2}, {3, 2}}, true});
            for (size_t i = 1; i + 1 < levels; ++i)
            {
                const Version coarser{i + 1, i + 2 == levels ? 1u : 2u};
                graph.add({Op::Up, {i, 2}, {coarser}, i == 1});
            }
            return mode == Bloom::Lens ? graph.compile({0, 1, lens}) : graph.compile({0, 1, 2});
        }

        static const char* name(Op op)
        {
            switch (op)
            {
                case Op::Classic: return "Classic";
                case Op::Down: return "Downsample";
                case Op::Up: return "Upsample";
                case Op::Lens: return "Lens";
            }
            return "?";
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro

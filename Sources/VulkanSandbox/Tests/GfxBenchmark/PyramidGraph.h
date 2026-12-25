#pragma once

#include "Render/Vulkan/RenderGraphCompiler.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One dispatch per mip or one raster pass per cube face. The same pyramid
    // schedule works for max depth (occlusion) and min depth (reflections).
    struct PyramidGraph
    {
        using Compiler = RenderGraphCompiler<uint32_t>;
        using Plan = Compiler::Plan;
        using Version = Compiler::Version;
        static constexpr size_t target = 0, depth = 1;

        static Result<Plan> reduce(uint32_t levels)
        {
            Compiler graph(2);
            EX_TRY(graph.describeImage(target, levels, 1));
            EX_TRY(graph.importImage(depth));
            Version input{depth, 0};
            for (uint32_t mip = 0; mip < levels; ++mip)
            {
                Version output{target, 1, {mip, 1}};
                graph.add({mip, output, {input}, false, Compiler::Kind::Compute});
                input = output;
            }
            return graph.compile({target});
        }

        static Result<Plan> capture()
        {
            // Only mip zero is attached. finishColorImage generates the remaining mips.
            Compiler graph(1);
            EX_TRY(graph.describeImage(target, 1, 6));
            for (uint32_t face = 0; face < 6; ++face)
                graph.add({face, {target, 1, {0, 1, face, 1}}, {}});
            return graph.compile({target});
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro

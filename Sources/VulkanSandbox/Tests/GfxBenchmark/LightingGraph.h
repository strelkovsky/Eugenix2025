#pragma once

#include "Measurement.h"
#include "Render/Vulkan/RenderGraphCompiler.h"

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct LightingGraph
    {
        enum class Op { Trace, Fill, Temporal, Spatial, Light, Contacts };
        enum Image : size_t { Base, Normal, Emission, Depth, Shadow, Previous, Raw, History, Filtered, Lit, HDR, Count };
        using Compiler = RenderGraphCompiler<Op>;
        using Plan = Compiler::Plan;
        using Kind = Compiler::Kind;
        using Version = Compiler::Version;

        struct Key
        {
            Shading shading;
            PassMode mode;
            bool contacts, profile;
            uint32_t width{}, height{};
            bool operator==(const Key&) const = default;
        };

        static Result<Plan> compile(Key key)
        {
            const bool ray = key.mode >= PassMode::Ray;
            const bool soft = key.mode >= PassMode::Soft;
            const bool fill = key.mode == PassMode::Checkerboard;
            if (key.shading == Shading::Forward || key.mode == PassMode::Forward || (ray && key.contacts))
                return fail(ErrorKind::Initialization, "Incompatible Bistro lighting passes");

            Compiler graph(Count);
            for (auto image : {Base, Normal, Emission, Depth})
                EX_TRY(graph.importImage(image, Compiler::Import::Attachment));
            Version mask{Shadow, 0};
            if (ray)
            {
                EX_TRY(graph.transientImage(Raw, {key.width, key.height}, VK_FORMAT_R32_SFLOAT));
                graph.add({Op::Trace, {Raw}, {{Normal, 0}, {Depth, 0}}, true, Kind::Compute});
                mask = {Raw};
                if (fill)
                {
                    // Fill reads the traced parity via imageLoad and writes the other parity.
                    mask = {Raw, 2};
                    graph.add({Op::Fill, mask, {{Normal, 0}, {Depth, 0}}, true, Kind::Compute});
                }
                if (soft)
                {
                    EX_TRY(graph.transientImage(Filtered, {key.width, key.height}, VK_FORMAT_R32_SFLOAT));
                    EX_TRY(graph.importImage(Previous));
                    graph.add({Op::Temporal, {History}, {{Normal, 0}, {Depth, 0}, mask, {Previous, 0}},
                               key.profile, Kind::Compute});
                    graph.add({Op::Spatial, {Filtered}, {{History}}, true, Kind::Compute});
                    mask = {Filtered};
                }
            }
            else
                EX_TRY(graph.importImage(Shadow));

            const Kind kind = key.shading == Shading::Deferred ? Kind::Graphics : Kind::Compute;
            graph.add({Op::Light, {key.contacts ? Lit : HDR},
                       {{Base, 0}, {Normal, 0}, {Emission, 0}, {Depth, 0}, mask}, true, kind});
            if (key.contacts)
                graph.add({Op::Contacts, {HDR}, {{Base, 0}, {Normal, 0}, {Emission, 0}, {Depth, 0}, {Lit}}, true});
            return soft ? graph.compile({HDR, History}) : graph.compile({HDR});
        }

        static const char* name(Op op)
        {
            switch (op)
            {
            case Op::Trace: return "Ray shadows";
            case Op::Fill: return "Checkerboard fill";
            case Op::Temporal: return "Temporal filter";
            case Op::Spatial: return "Spatial filter";
            case Op::Light: return "Deferred lighting";
            case Op::Contacts: return "Contact shadows";
            }
            return "?";
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro

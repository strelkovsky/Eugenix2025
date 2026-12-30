#include "MaterialVariants.h"

namespace Eugenix::Vulkan::Materials
{
    Status GltfVariant::apply(Pipelines::Program& program, Binding binding) const
    {
        const bool indexed = binding == Binding::Bindless;
        if (_pass == Pass::Water && indexed)
            return fail(ErrorKind::InvalidState, "Water requires sorted direct draws");
        if (_pass == Pass::Depth && !indexed)
            return fail(ErrorKind::InvalidState, "Camera depth requires the bindless material table");

        const char* prefix = indexed ? "BistroGltfBindless" : "BistroGltf";
        program.usesTextureTable = indexed;
        program.vertex = prefix;
        program.fragment = prefix;
        switch (_pass)
        {
        case Pass::Depth:
            program.vertex = "BistroGltfDepth.vert";
            program.fragment += "Shadow.frag";
            return {};
        case Pass::Shadow:
            program.vertex += "Shadow.vert";
            program.fragment += "Shadow.frag";
            return {};
        case Pass::Planar:
        case Pass::Water:
            program.vertex += ".vert";
            program.fragment += _pass == Pass::Planar ? "Planar" : "Water";
            program.fragment += _lighting == Lighting::IBL ? "IBL.frag" : ".frag";
            return {};
        case Pass::Camera:
            break;
        }

        program.vertex += _outputs.motion ? "Motion.vert" : ".vert";
        auto& fragment = program.fragment;
        // The three original velocity variants predate the combined effect suffixes.
        if (_outputs.motion && !_outputs.gtao && !_outputs.contact && !_outputs.ssgi)
        {
            fragment += _lighting == Lighting::SSR ? "Motion.frag" :
                        _lighting == Lighting::IBL ? "VelocityIBL.frag" : "Velocity.frag";
            return {};
        }
        if (_lighting == Lighting::IBL)
            fragment += "IBL";
        if (_lighting == Lighting::SSR)
            fragment += "SSR";
        if (_outputs.gtao)
            fragment += "GTAO";
        if (_outputs.contact)
            fragment += "Contact";
        if (_outputs.ssgi)
            fragment += "SSGI";
        fragment += _outputs.motion ? "Motion.frag" : ".frag";
        return {};
    }

    const char* bistroFragment(BistroShading shading, BistroPath path)
    {
        switch (path)
        {
        case BistroPath::Direct:
            return shading == BistroShading::GBuffer ? "BistroGBuffer.frag" :
                   shading == BistroShading::ForwardSSR ? "BistroForwardSSR.frag" : "Bistro.frag";
        case BistroPath::Bindless:
            return shading == BistroShading::GBuffer ? "BistroBindlessGBuffer.frag" :
                   shading == BistroShading::ForwardSSR ? "BistroBindlessForwardSSR.frag" : "BistroBindless.frag";
        case BistroPath::Task:
            return shading == BistroShading::GBuffer ? "BistroTaskGBuffer.frag" :
                   shading == BistroShading::ForwardSSR ? "BistroTaskForwardSSR.frag" : "BistroTask.frag";
        }
        return nullptr;
    }
} // namespace Eugenix::Vulkan::Materials

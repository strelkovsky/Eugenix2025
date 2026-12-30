#pragma once

#include "Pipeline.h"

namespace Eugenix::Vulkan::Materials
{
    enum class Lighting { Analytic, IBL, SSR };
    enum class Binding { Direct, Bindless };

    struct Outputs
    {
        bool gtao{}, contact{}, ssgi{}, motion{};
    };

    // Only the camera pass writes optional attachments. Captures and shadows
    // have fixed interfaces regardless of the previous camera configuration.
    class GltfVariant
    {
      public:
        static GltfVariant camera(Lighting lighting, Outputs outputs = {})
        {
            return {Pass::Camera, lighting, outputs};
        }
        static GltfVariant planar(bool ibl) { return {Pass::Planar, ibl ? Lighting::IBL : Lighting::Analytic}; }
        static GltfVariant water(bool ibl) { return {Pass::Water, ibl ? Lighting::IBL : Lighting::Analytic}; }
        static GltfVariant shadow() { return {Pass::Shadow}; }
        static GltfVariant depth() { return {Pass::Depth}; }

        // Preserve raster state, specialization and the render target signature.
        Status apply(Pipelines::Program& program, Binding binding) const;

      private:
        enum class Pass { Camera, Planar, Water, Shadow, Depth };
        GltfVariant(Pass pass, Lighting lighting = Lighting::Analytic, Outputs outputs = {})
            : _pass(pass), _lighting(lighting), _outputs(outputs) {}

        Pass _pass;
        Lighting _lighting;
        Outputs _outputs;
    };

    enum class BistroShading { Forward, ForwardSSR, GBuffer };
    enum class BistroPath { Direct, Bindless, Task };

    const char* bistroFragment(BistroShading shading, BistroPath path);
} // namespace Eugenix::Vulkan::Materials

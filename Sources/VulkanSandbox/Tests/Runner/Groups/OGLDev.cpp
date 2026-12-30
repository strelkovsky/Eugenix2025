#include "../RegisterSample.h"
#include "../../OGLDevAppBase.h"
#include "../../OGLDevAppBase-TryingSkeletal.h"
#include "../../39-SilhouetteApp.h"
#include "../../30-TessellationApp.h"
#include "../../31-PNTrianglesApp.h"
#include "../../33-InstancingApp.h"
#include "../../35-DeferredShadingApp.h"
#include "../../36-DeferredLightingApp.h"
#include "../../37-DeferredStencilApp.h"
#include "../../41-MotionBlurApp.h"
#include "../../42-ShadowPCFApp.h"
#include "../../43-PointShadowApp.h"
#include "../../45-SSAOApp.h"
#include "../../46-SSAODepthApp.h"
#include "../../47-DirectionalShadowApp.h"
#include "../../48-TweakUIApp.h"
#include "../../49-CascadedShadowApp.h"
#include "../../51-QuadTessellationApp.h"
#include "../../53-VertexPullingApp.h"
#include "../../54-EndlessGridApp.h"
#include "../../55-GLMCameraApp.h"
#include "../../56-CubemapConversionApp.h"
#include "../../57-ComputeParticlesApp.h"
#include "../../58-IndirectRenderingApp.h"
#include "../../59-BindlessTexturesApp.h"
#include "../../60-FresnelEnvironmentApp.h"
#include "../../61-ComputeClothApp.h"
#include "../../62-SSAOVideoApp.h"
#include "../../63-HDRToneMappingApp.h"
#include "../../64-PBRGLTFApp.h"
#include "../../65-ClearcoatApp.h"
#include "../../66-BloomApp.h"
#include "../../67-ProjectedTextureApp.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using namespace Tutorial;
    using Browser::Topic;

    Entries OGLDev()
    {
        static constexpr TestEntry entries[] = {
            sample<OGLDevAppBase>("30", "OGLDevAppBase",
                Browser::OGLDev, Topic::Basics, "OGLDev base scene"),
            sample<OGLDevSkeletalApp>("31", "OGLDev skeletal animation",
                Browser::OGLDev, Topic::Animation, "Skeletal animation"),
            sample<OGLDevSilhouetteApp>("32", "OGLDev 39 - silhouette detection",
                Browser::OGLDev, Topic::Geometry, "Silhouette detection"),
            sample<OGLDevTessellationApp>("40", "OGLDev 30 - basic tessellation",
                Browser::OGLDev, Topic::Geometry, "Basic tessellation"),
            sample<OGLDevPNTrianglesApp>("41", "OGLDev 31 - PN triangles",
                Browser::OGLDev, Topic::Geometry, "PN triangles"),
            sample<OGLDevInstancingApp>("42", "OGLDev 33 - instanced rendering",
                Browser::OGLDev, Topic::Geometry, "Instanced rendering"),
            sample<OGLDevDeferred35App>("43", "OGLDev 35 - deferred G-buffer",
                Browser::OGLDev, Topic::Lighting, "Deferred G-buffer"),
            sample<OGLDevDeferred36App>("44", "OGLDev 36 - deferred lighting",
                Browser::OGLDev, Topic::Lighting, "Deferred lighting"),
            sample<OGLDevDeferred37App>("45", "OGLDev 37 - stencil light volumes",
                Browser::OGLDev, Topic::Lighting, "Stencil light volumes"),
            sample<OGLDevMotionBlur41App>("46", "OGLDev 41 - object motion blur",
                Browser::OGLDev, Topic::Post, "Object motion blur"),
            sample<OGLDevPCF42App>("47", "OGLDev 42 - shadow PCF",
                Browser::OGLDev, Topic::Shadows, "Shadow PCF"),
            sample<OGLDevPointShadow43App>("48", "OGLDev 43 - point light shadows",
                Browser::OGLDev, Topic::Shadows, "Point light shadows"),
            sample<OGLDevSSAO45App>("49", "OGLDev 45 - screen space ambient occlusion",
                Browser::OGLDev, Topic::Shadows, "SSAO"),
            sample<OGLDevSSAO46App>("53", "OGLDev 46 - SSAO depth reconstruction",
                Browser::OGLDev, Topic::Shadows, "SSAO depth reconstruction"),
            sample<OGLDevDirectionalShadow47App>("54", "OGLDev 47 - directional shadow mapping",
                Browser::OGLDev, Topic::Shadows, "Directional shadow mapping"),
            sample<OGLDevTweakUI48App>("55", "OGLDev 48 - scene controls",
                Browser::OGLDev, Topic::Basics, "Scene controls"),
            sample<OGLDevCascadedShadow49App>("56", "OGLDev 49 - cascaded shadow mapping",
                Browser::OGLDev, Topic::Shadows, "Cascaded shadow maps"),
            sample<OGLDevQuadTessellation51App>("57", "OGLDev video 51 - quad tessellation",
                Browser::OGLDev, Topic::Geometry, "Quad tessellation"),
            sample<OGLDevVertexPulling53App>("58", "OGLDev video 53 - vertex pulling",
                Browser::OGLDev, Topic::Geometry, "Vertex pulling"),
            sample<OGLDevEndlessGrid54App>("59", "OGLDev video 54 - endless grid",
                Browser::OGLDev, Topic::Geometry, "Endless grid"),
            sample<OGLDevGLMCamera55App>("60", "OGLDev video 55 - GLM camera",
                Browser::OGLDev, Topic::Basics, "GLM camera"),
            sample<OGLDevCubemap56App>("61", "OGLDev video 56 - panorama to cubemap",
                Browser::OGLDev, Topic::Materials, "Panorama to cubemap"),
            sample<OGLDevComputeParticles57App>("62", "OGLDev video 57 - compute particles",
                Browser::OGLDev, Topic::Compute, "Compute particles", {128, 1}),
            sample<OGLDevIndirectRendering58App>("63", "OGLDev video 58 - indirect rendering",
                Browser::OGLDev, Topic::Geometry, "Indirect rendering"),
            sample<OGLDevBindlessTextures59App>("64", "OGLDev video 59 - bindless textures",
                Browser::OGLDev, Topic::Materials, "Bindless textures"),
            sample<OGLDevFresnel60App>("65", "OGLDev video 60 - Fresnel environment",
                Browser::OGLDev, Topic::Materials, "Fresnel environment"),
            sample<OGLDevComputeCloth61App>("66", "OGLDev video 61 - compute cloth",
                Browser::OGLDev, Topic::Compute, "Compute cloth", {8, 8}),
            sample<OGLDevSSAOVideo62App>("67", "OGLDev video 62 - SSAO",
                Browser::OGLDev, Topic::Shadows, "SSAO"),
            sample<OGLDevHDR63App>("68", "OGLDev video 63 - HDR tone mapping",
                Browser::OGLDev, Topic::Post, "HDR tone mapping", {256, 1}, {16, 16}),
            sample<OGLDevPBR64App>("69", "OGLDev video 64 - PBR glTF",
                Browser::OGLDev, Topic::Materials, "PBR glTF"),
            sample<OGLDevClearcoat65App>("70", "OGLDev video 65 - clearcoat",
                Browser::OGLDev, Topic::Materials, "Clearcoat"),
            sample<OGLDevBloom66App>("72", "OGLDev video 66 - bloom",
                Browser::OGLDev, Topic::Post, "Bloom"),
            sample<OGLDevProjectedTexture67App>("73", "OGLDev video 67 - projected textures",
                Browser::OGLDev, Topic::Materials, "Projected textures"),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups

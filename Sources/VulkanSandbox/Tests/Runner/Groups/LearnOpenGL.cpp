#include "../RegisterSample.h"
#include "../../LearnOpenGLApp-Current.h"
#include "../../LearnOpenGLApp-ColorBlending.h"
#include "../../LearnOpenGLApp-CullFace.h"
#include "../../LearnOpenGLApp-Framebuffers.h"
#include "../../LearnOpenGLApp-Lighting.h"
#include "../../LearnOpenGLApp-Skybox.h"
#include "../../LearnOpenGLApp-Stencil.h"
#include "../../LearnOpenGLApp-Environment.h"
#include "../../LearnOpenGLApp-AdvancedData.h"
#include "../../LearnOpenGLApp-AdvancedGLSL.h"
#include "../../LearnOpenGLApp-GeometryShader.h"
#include "../../LearnOpenGLApp-Instancing.h"
#include "../../LearnOpenGLApp-AntiAliasing.h"
#include "../../LearnOpenGLApp-AdvancedLighting.h"
#include "../../LearnOpenGLApp-GammaCorrection.h"
#include "../../LearnOpenGLApp-ShadowMapping.h"
#include "../../LearnOpenGLApp-PointShadows.h"
#include "../../LearnOpenGLApp-NormalMapping.h"
#include "../../LearnOpenGLApp-ParallaxMapping.h"
#include "../../LearnOpenGLApp-PBRLighting.h"
#include "../../LearnOpenGLApp-PBRIBL.h"
#include "../../LearnOpenGLApp-TextRendering.h"
#include "../../LearnOpenGLApp-Breakout.h"
#include "../../LearnOpenGLApp-WeightedOIT.h"
#include "../../LearnOpenGLApp-SceneGraph.h"
#include "../../LearnOpenGLApp-Heightmap.h"
#include "../../LearnOpenGLApp-ComputeImage.h"
#include "../../LearnOpenGLApp-PhysBloom.h"
#include "../../LearnOpenGLApp-AreaLights.h"
#include "../../LearnOpenGLApp-SkeletalAnimation.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using namespace Tutorial;
    using Browser::Topic;

    Entries LearnOpenGL()
    {
        static constexpr TestEntry entries[] = {
            sample<LearnOpenGLCurrentApp>("13", "LearnOpenGLCurrent",
                Browser::LearnOpenGL, Topic::Basics, "Camera and lighting"),
            sample<LearnOpenGLColorBlendingApp>("14", "LearnOpenGLBlending",
                Browser::LearnOpenGL, Topic::Materials, "Color blending"),
            sample<LearnOpenGLCullFaceApp>("15", "LearnOpenGLCullFace",
                Browser::LearnOpenGL, Topic::Geometry, "Face culling"),
            sample<LearnOpenGLFramebuffersApp>("16", "LearnOpenGLFramebuffers",
                Browser::LearnOpenGL, Topic::Post, "Framebuffers"),
            sample<LearnOpenGLLightingApp>("17", "LearnOpenGLLighting",
                Browser::LearnOpenGL, Topic::Lighting, "Lighting"),
            sample<LearnOpenGLSkyboxApp>("18", "LearnOpenGLSkybox",
                Browser::LearnOpenGL, Topic::Scenes, "Skybox"),
            sample<LearnOpenGLStencilApp>("19", "LearnOpenGLStencil",
                Browser::LearnOpenGL, Topic::Geometry, "Stencil testing"),
            sample<LearnOpenGLEnvironmentApp>("20", "LearnOpenGL - environment mapping",
                Browser::LearnOpenGL, Topic::Materials, "Environment mapping"),
            sample<LearnOpenGLAdvancedDataApp>("21", "LearnOpenGL - advanced data",
                Browser::LearnOpenGL, Topic::Basics, "Advanced data"),
            sample<LearnOpenGLAdvancedGLSLApp>("22", "LearnOpenGL - advanced GLSL",
                Browser::LearnOpenGL, Topic::Basics, "Advanced GLSL"),
            sample<LearnOpenGLGeometryShaderApp>("23", "LearnOpenGL - geometry shader",
                Browser::LearnOpenGL, Topic::Geometry, "Geometry shader"),
            sample<LearnOpenGLInstancingApp>("24", "LearnOpenGL - instancing",
                Browser::LearnOpenGL, Topic::Geometry, "Instancing"),
            sample<LearnOpenGLAntiAliasingApp>("25", "LearnOpenGL - anti aliasing",
                Browser::LearnOpenGL, Topic::Post, "Anti-aliasing (MSAA)"),
            sample<LearnOpenGLAdvancedLightingApp>("26", "LearnOpenGL - advanced lighting",
                Browser::LearnOpenGL, Topic::Lighting, "Advanced lighting"),
            sample<LearnOpenGLGammaCorrectionApp>("27", "LearnOpenGL - gamma correction",
                Browser::LearnOpenGL, Topic::Lighting, "Gamma correction"),
            sample<LearnOpenGLShadowMappingApp>("28", "LearnOpenGL - shadow mapping",
                Browser::LearnOpenGL, Topic::Shadows, "Shadow mapping"),
            sample<LearnOpenGLPointShadowsApp>("29", "LearnOpenGL - point shadows",
                Browser::LearnOpenGL, Topic::Shadows, "Point shadows"),
            sample<LearnOpenGLNormalMappingApp>("33", "LearnOpenGL - normal mapping",
                Browser::LearnOpenGL, Topic::Materials, "Normal mapping"),
            sample<LearnOpenGLParallaxMappingApp>("34", "LearnOpenGL - parallax mapping",
                Browser::LearnOpenGL, Topic::Materials, "Parallax mapping"),
            sample<LearnOpenGLPBRLightingApp>("35", "LearnOpenGL - PBR lighting",
                Browser::LearnOpenGL, Topic::Lighting, "PBR lighting"),
            sample<LearnOpenGLPBRIBLApp>("36", "LearnOpenGL - PBR image-based lighting",
                Browser::LearnOpenGL, Topic::Lighting, "PBR image-based lighting", {8, 8}),
            sample<LearnOpenGLTextRenderingApp>("37", "LearnOpenGL - text rendering",
                Browser::LearnOpenGL, Topic::Diagnostics, "Text rendering"),
            sample<LearnOpenGLBreakoutApp>("38", "LearnOpenGL - Breakout",
                Browser::LearnOpenGL, Topic::Games, "Breakout"),
            sample<LearnOpenGLWeightedOITApp>("39", "LearnOpenGL - weighted OIT",
                Browser::LearnOpenGL, Topic::Materials, "Weighted OIT"),
            sample<LearnOpenGLSceneGraphApp>("74", "LearnOpenGL - scene graph and frustum culling",
                Browser::LearnOpenGL, Topic::Scenes, "Scene graph and frustum culling"),
            sample<LearnOpenGLHeightmapApp>("75", "LearnOpenGL - CPU heightmap",
                Browser::LearnOpenGL, Topic::Geometry, "CPU heightmap"),
            sample<LearnOpenGLComputeImageApp>("76", "LearnOpenGL - compute image",
                Browser::LearnOpenGL, Topic::Compute, "Compute image", {8, 8}),
            sample<LearnOpenGLPhysBloomApp>("77", "LearnOpenGL - physically based bloom",
                Browser::LearnOpenGL, Topic::Post, "Physically based bloom"),
            sample<LearnOpenGLAreaLightsApp>("78", "LearnOpenGL - LTC area lights",
                Browser::LearnOpenGL, Topic::Lighting, "LTC area lights"),
            sample<LearnOpenGLSkeletalAnimationApp>("79", "LearnOpenGL - skeletal animation",
                Browser::LearnOpenGL, Topic::Animation, "Skeletal animation"),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups

#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include "Original/Isometric.h"
#include "Original/Loaders.h"
#include "Original/Match2.h"
#include "Original/Primitives.h"
#include "Original/SceneSystem.h"
#include "Original/ShaderEnv.h"
#include "Original/SpidexEngine.h"
#include "Original/TicTacToe.h"
#include "DebugDrawApp.h"
#include "VectorProductApp.h"
#include "GfxBenchmark/GfxBenchmark.h"
#include "1-ClearArea.h"
#include "2.0-Triangle.h"
#include "2.1-TriangleDynamicRendering.h"
#include "2.2-TriangleRendererDrafts.h"
#include "3.0-UBO.h"
#include "4.0-Texture.h"
#include "LearnOpenGLApp-Current.h"
#include "LearnOpenGLApp-ColorBlending.h"
#include "LearnOpenGLApp-CullFace.h"
#include "LearnOpenGLApp-Framebuffers.h"
#include "LearnOpenGLApp-Lighting.h"
#include "LearnOpenGLApp-Skybox.h"
#include "LearnOpenGLApp-Stencil.h"
#include "LearnOpenGLApp-Environment.h"
#include "LearnOpenGLApp-AdvancedData.h"
#include "LearnOpenGLApp-AdvancedGLSL.h"
#include "LearnOpenGLApp-GeometryShader.h"
#include "LearnOpenGLApp-Instancing.h"
#include "LearnOpenGLApp-AntiAliasing.h"
#include "LearnOpenGLApp-AdvancedLighting.h"
#include "LearnOpenGLApp-GammaCorrection.h"
#include "LearnOpenGLApp-ShadowMapping.h"
#include "LearnOpenGLApp-PointShadows.h"
#include "LearnOpenGLApp-NormalMapping.h"
#include "LearnOpenGLApp-ParallaxMapping.h"
#include "LearnOpenGLApp-PBRLighting.h"
#include "LearnOpenGLApp-PBRIBL.h"
#include "LearnOpenGLApp-TextRendering.h"
#include "LearnOpenGLApp-Breakout.h"
#include "LearnOpenGLApp-WeightedOIT.h"
#include "LearnOpenGLApp-SceneGraph.h"
#include "LearnOpenGLApp-Heightmap.h"
#include "LearnOpenGLApp-ComputeImage.h"
#include "LearnOpenGLApp-PhysBloom.h"
#include "LearnOpenGLApp-AreaLights.h"
#include "LearnOpenGLApp-SkeletalAnimation.h"
#include "OGLDevAppBase.h"
#include "OGLDevAppBase-TryingSkeletal.h"
#include "39-SilhouetteApp.h"
#include "30-TessellationApp.h"
#include "31-PNTrianglesApp.h"
#include "33-InstancingApp.h"
#include "35-DeferredShadingApp.h"
#include "36-DeferredLightingApp.h"
#include "37-DeferredStencilApp.h"
#include "41-MotionBlurApp.h"
#include "42-ShadowPCFApp.h"
#include "43-PointShadowApp.h"
#include "45-SSAOApp.h"
#include "46-SSAODepthApp.h"
#include "47-DirectionalShadowApp.h"
#include "48-TweakUIApp.h"
#include "49-CascadedShadowApp.h"
#include "51-QuadTessellationApp.h"
#include "53-VertexPullingApp.h"
#include "54-EndlessGridApp.h"
#include "55-GLMCameraApp.h"
#include "56-CubemapConversionApp.h"
#include "57-ComputeParticlesApp.h"
#include "58-IndirectRenderingApp.h"
#include "59-BindlessTexturesApp.h"
#include "60-FresnelEnvironmentApp.h"
#include "61-ComputeClothApp.h"
#include "62-SSAOVideoApp.h"
#include "63-HDRToneMappingApp.h"
#include "64-PBRGLTFApp.h"
#include "65-ClearcoatApp.h"
#include "66-BloomApp.h"
#include "67-ProjectedTextureApp.h"

#include <charconv>
#include <format>
#include <memory>
#include <string_view>
#include <type_traits>

namespace
{
    using namespace Eugenix::Vulkan;
    using namespace Eugenix::Vulkan::Tutorial;

    struct TestEntry
    {
        std::string_view key;
        const char* title;
        std::shared_ptr<VulkanSampleApp> (*make)(const char*, int);
        bool tutorial;
    };

    template <class App> constexpr TestEntry RegisterTest(std::string_view key, const char* title)
    {
        return {key, title,
                [](const char* name, int frames) -> std::shared_ptr<VulkanSampleApp>
                {
                    if constexpr (std::is_base_of_v<SampleApp, App>)
                        return std::make_shared<App>(name, frames);
                    else
                    {
                        auto app = std::make_shared<App>();
                        app->setFrameLimit(frames);
                        return app;
                    }
                },
                std::is_base_of_v<SampleApp, App>};
    }

#define REGISTER_TEST(KEY, TITLE, TYPE) RegisterTest<TYPE>(KEY, TITLE)

    constexpr TestEntry tests[] = {
        REGISTER_TEST("1", "Clear", ClearAreaApp),
        REGISTER_TEST("2", "Triangle", TriangleApp),
        REGISTER_TEST("3", "Dynamic rendering", TriangleDynRenderApp),
        REGISTER_TEST("4", "UBO", UBOApp),
        REGISTER_TEST("5", "Texture", TexturedApp),

        REGISTER_TEST("gl1", "TriangleApp", Original::TriangleApp),
        REGISTER_TEST("gl2", "SquareApp", Original::SquareApp<false>),
        REGISTER_TEST("gl3", "SimpleCameraApp", Original::PrimitiveScene<Original::SceneKind::Camera>),
        REGISTER_TEST("gl4", "TextureApp", Original::PrimitiveScene<Original::SceneKind::Texture>),
        REGISTER_TEST("gl5", "TinyObjLoader", Original::LoaderApp<true>),
        REGISTER_TEST("6", "AssimpLoader", Original::LoaderApp<false>),
        REGISTER_TEST("7", "SceneSystem", Original::SceneSystemApp),
        REGISTER_TEST("8", "Skybox", Original::PrimitiveScene<Original::SceneKind::Skybox>),
        REGISTER_TEST("9", "BinaryShadersSquad", Original::SquareApp<true>),
        REGISTER_TEST("10", "MainSandbox", Original::PrimitiveScene<Original::SceneKind::Sandbox>),
        REGISTER_TEST("11", "ShaderEnv", Original::ShaderEnvApp),
        REGISTER_TEST("12", "UBOTestApp", Original::PrimitiveScene<Original::SceneKind::Uniforms>),
        REGISTER_TEST("13", "LearnOpenGLCurrent", LearnOpenGLCurrentApp),
        REGISTER_TEST("14", "LearnOpenGLBlending", LearnOpenGLColorBlendingApp),
        REGISTER_TEST("15", "LearnOpenGLCullFace", LearnOpenGLCullFaceApp),
        REGISTER_TEST("16", "LearnOpenGLFramebuffers", LearnOpenGLFramebuffersApp),
        REGISTER_TEST("17", "LearnOpenGLLighting", LearnOpenGLLightingApp),
        REGISTER_TEST("18", "LearnOpenGLSkybox", LearnOpenGLSkyboxApp),
        REGISTER_TEST("19", "LearnOpenGLStencil", LearnOpenGLStencilApp),
        REGISTER_TEST("20", "LearnOpenGL - environment mapping", LearnOpenGLEnvironmentApp),
        REGISTER_TEST("21", "LearnOpenGL - advanced data", LearnOpenGLAdvancedDataApp),
        REGISTER_TEST("22", "LearnOpenGL - advanced GLSL", LearnOpenGLAdvancedGLSLApp),
        REGISTER_TEST("23", "LearnOpenGL - geometry shader", LearnOpenGLGeometryShaderApp),
        REGISTER_TEST("24", "LearnOpenGL - instancing", LearnOpenGLInstancingApp),
        REGISTER_TEST("25", "LearnOpenGL - anti aliasing", LearnOpenGLAntiAliasingApp),
        REGISTER_TEST("26", "LearnOpenGL - advanced lighting", LearnOpenGLAdvancedLightingApp),
        REGISTER_TEST("27", "LearnOpenGL - gamma correction", LearnOpenGLGammaCorrectionApp),
        REGISTER_TEST("28", "LearnOpenGL - shadow mapping", LearnOpenGLShadowMappingApp),
        REGISTER_TEST("29", "LearnOpenGL - point shadows", LearnOpenGLPointShadowsApp),
        REGISTER_TEST("33", "LearnOpenGL - normal mapping", LearnOpenGLNormalMappingApp),
        REGISTER_TEST("34", "LearnOpenGL - parallax mapping", LearnOpenGLParallaxMappingApp),
        REGISTER_TEST("35", "LearnOpenGL - PBR lighting", LearnOpenGLPBRLightingApp),
        REGISTER_TEST("36", "LearnOpenGL - PBR image-based lighting", LearnOpenGLPBRIBLApp),
        REGISTER_TEST("37", "LearnOpenGL - text rendering", LearnOpenGLTextRenderingApp),
        REGISTER_TEST("38", "LearnOpenGL - Breakout", LearnOpenGLBreakoutApp),
        REGISTER_TEST("39", "LearnOpenGL - weighted OIT", LearnOpenGLWeightedOITApp),
        REGISTER_TEST("74", "LearnOpenGL - scene graph and frustum culling", LearnOpenGLSceneGraphApp),
        REGISTER_TEST("75", "LearnOpenGL - CPU heightmap", LearnOpenGLHeightmapApp),
        REGISTER_TEST("76", "LearnOpenGL - compute image", LearnOpenGLComputeImageApp),
        REGISTER_TEST("77", "LearnOpenGL - physically based bloom", LearnOpenGLPhysBloomApp),
        REGISTER_TEST("78", "LearnOpenGL - LTC area lights", LearnOpenGLAreaLightsApp),
        REGISTER_TEST("79", "LearnOpenGL - skeletal animation", LearnOpenGLSkeletalAnimationApp),

        REGISTER_TEST("30", "OGLDevAppBase", OGLDevAppBase),
        REGISTER_TEST("31", "OGLDev skeletal animation", OGLDevSkeletalApp),
        REGISTER_TEST("32", "OGLDev 39 - silhouette detection", OGLDevSilhouetteApp),
        REGISTER_TEST("40", "OGLDev 30 - basic tessellation", OGLDevTessellationApp),
        REGISTER_TEST("41", "OGLDev 31 - PN triangles", OGLDevPNTrianglesApp),
        REGISTER_TEST("42", "OGLDev 33 - instanced rendering", OGLDevInstancingApp),
        REGISTER_TEST("43", "OGLDev 35 - deferred G-buffer", OGLDevDeferred35App),
        REGISTER_TEST("44", "OGLDev 36 - deferred lighting", OGLDevDeferred36App),
        REGISTER_TEST("45", "OGLDev 37 - stencil light volumes", OGLDevDeferred37App),
        REGISTER_TEST("46", "OGLDev 41 - object motion blur", OGLDevMotionBlur41App),
        REGISTER_TEST("47", "OGLDev 42 - shadow PCF", OGLDevPCF42App),
        REGISTER_TEST("48", "OGLDev 43 - point light shadows", OGLDevPointShadow43App),
        REGISTER_TEST("49", "OGLDev 45 - screen space ambient occlusion", OGLDevSSAO45App),
        REGISTER_TEST("53", "OGLDev 46 - SSAO depth reconstruction", OGLDevSSAO46App),
        REGISTER_TEST("54", "OGLDev 47 - directional shadow mapping", OGLDevDirectionalShadow47App),
        REGISTER_TEST("55", "OGLDev 48 - scene controls", OGLDevTweakUI48App),
        REGISTER_TEST("56", "OGLDev 49 - cascaded shadow mapping", OGLDevCascadedShadow49App),
        REGISTER_TEST("57", "OGLDev video 51 - quad tessellation", OGLDevQuadTessellation51App),
        REGISTER_TEST("58", "OGLDev video 53 - vertex pulling", OGLDevVertexPulling53App),
        REGISTER_TEST("59", "OGLDev video 54 - endless grid", OGLDevEndlessGrid54App),
        REGISTER_TEST("60", "OGLDev video 55 - GLM camera", OGLDevGLMCamera55App),
        REGISTER_TEST("61", "OGLDev video 56 - panorama to cubemap", OGLDevCubemap56App),
        REGISTER_TEST("62", "OGLDev video 57 - compute particles", OGLDevComputeParticles57App),
        REGISTER_TEST("63", "OGLDev video 58 - indirect rendering", OGLDevIndirectRendering58App),
        REGISTER_TEST("64", "OGLDev video 59 - bindless textures", OGLDevBindlessTextures59App),
        REGISTER_TEST("65", "OGLDev video 60 - Fresnel environment", OGLDevFresnel60App),
        REGISTER_TEST("66", "OGLDev video 61 - compute cloth", OGLDevComputeCloth61App),
        REGISTER_TEST("67", "OGLDev video 62 - SSAO", OGLDevSSAOVideo62App),
        REGISTER_TEST("68", "OGLDev video 63 - HDR tone mapping", OGLDevHDR63App),
        REGISTER_TEST("69", "OGLDev video 64 - PBR glTF", OGLDevPBR64App),
        REGISTER_TEST("70", "OGLDev video 65 - clearcoat", OGLDevClearcoat65App),
        REGISTER_TEST("72", "OGLDev video 66 - bloom", OGLDevBloom66App),
        REGISTER_TEST("73", "OGLDev video 67 - projected textures", OGLDevProjectedTexture67App),
        REGISTER_TEST("50", "TicTacToe", Original::TicTacToeApp),
        REGISTER_TEST("51", "Match2", Original::Match2App),
        REGISTER_TEST("52", "Isometric", Original::IsometricApp),
        REGISTER_TEST("71", "SpidexEngineApp", Original::SpidexEngineApp),
        REGISTER_TEST("80", "DebugDraw", DebugDrawApp),
        REGISTER_TEST("81", "GfxBenchmark - Bistro", GfxBenchmark),
        REGISTER_TEST("82", "Compute - Cooperative Vector", VectorProductApp),
    };
#undef REGISTER_TEST

    class TestRunner
    {
      public:
        static void List(bool tutorialsOnly)
        {
            for (const auto& test : tests)
                if (!tutorialsOnly || test.tutorial)
                    std::cout << test.key << " - " << test.title << '\n';
        }

        static const TestEntry* Find(std::string_view key)
        {
            for (const auto& test : tests)
                if (test.key == key)
                    return &test;
            return nullptr;
        }

        static int Run(const TestEntry& test, int frames, int inFlight)
        {
            std::cout << "Running " << test.key << " - " << test.title << std::endl;
            auto app = test.make(test.title, frames);
            if (inFlight == 1)
                app->useSingleFrame();
            return app->Run(std::format("{} - {}", test.key, test.title));
        }

        static int Menu(int frames, int inFlight)
        {
            const TestEntry* last = nullptr;
            for (;;)
            {
                std::cout << "Select Test (q - exit";
                if (last)
                    std::cout << ", Enter - rerun \"" << last->key << "\"";
                std::cout << "):\n\n";
                List(false);
                std::cout << "\n> " << std::flush;
                std::string input;
                if (!std::getline(std::cin, input))
                    return 0;

                auto first = input.find_first_not_of(" \t\r\n");
                const TestEntry* chosen = last;
                if (first != std::string::npos)
                {
                    auto key = input.substr(first, input.find_last_not_of(" \t\r\n") - first + 1);
                    if (key == "q" || key == "Q")
                        return 0;
                    chosen = Find(key);
                    if (!chosen)
                        std::cout << "Unknown test: \"" << key << "\"\n\n";
                }
                if (!chosen)
                    continue;

                last = chosen;
                int result = Run(*chosen, frames, inFlight);
                std::cout << "\nApp exit with code - " << result << "\n\n";
            }
        }
    };
} // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--list")
    {
        TestRunner::List(true);
        return 0;
    }

    int frames = 0;
    int inFlight = Swapchain::MAX_FRAMES_IN_FLIGHT;
    int next = 1;
    const TestEntry* test = nullptr;
    if (next < argc && std::string_view(argv[next]) != "--frames" &&
        std::string_view(argv[next]) != "--frames-in-flight")
    {
        if (std::string_view(argv[next]) == "--sample")
            ++next;
        if (next == argc || !(test = TestRunner::Find(argv[next++])))
        {
            std::cerr << "Missing or unknown test. Use --list.\n";
            return 2;
        }
    }
    while (next < argc)
    {
        std::string_view key = argv[next++];
        if (next == argc || (key != "--frames" && key != "--frames-in-flight"))
            return 2;
        std::string_view value = argv[next++];
        int& count = key == "--frames" ? frames : inFlight;
        auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), count);
        if (error != std::errc{} || end != value.data() + value.size() || count < 1 ||
            (key == "--frames-in-flight" && count > Swapchain::MAX_FRAMES_IN_FLIGHT))
            return 2;
    }

    std::error_code ec;
    std::filesystem::current_path(SANDBOX_ASSETS, ec);
    if (ec)
    {
        std::cerr << "Cannot open assets directory " << SANDBOX_ASSETS << ": " << ec.message() << '\n';
        return EXIT_FAILURE;
    }
    return test ? TestRunner::Run(*test, frames, inFlight) : TestRunner::Menu(frames, inFlight);
}

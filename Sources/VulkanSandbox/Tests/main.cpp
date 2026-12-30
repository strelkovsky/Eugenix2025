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
#include "GameApp.h"
#include "VectorProductApp.h"
#include "SunCourtApp.h"
#include "GltfViewerApp.h"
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

#include "Browser/SampleBrowser.h"
#include "Benchmark/VisualDiff.h"

#include <charconv>
#include <format>
#include <memory>
#include <string_view>
#include <type_traits>

namespace
{
    using namespace Eugenix::Vulkan;
    using namespace Eugenix::Vulkan::Tutorial;

    using Browser::TestEntry;

    template <class App>
    constexpr TestEntry RegisterTest(std::string_view key, const char* title, Browser::Collection group,
                                     Browser::Topic topic, const char* label,
                                     Browser::Workgroup first = {}, Browser::Workgroup second = {})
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
                std::is_base_of_v<SampleApp, App>, group, topic, label, {first, second}};
    }

#define REGISTER_TEST(KEY, TITLE, TYPE, GROUP, TOPIC, ...) \
    RegisterTest<TYPE>(KEY, TITLE, Browser::GROUP, Browser::Topic::TOPIC, __VA_ARGS__)

    constexpr TestEntry tests[] = {
        REGISTER_TEST("1", "Clear", ClearAreaApp, Basics, Basics, "Clear color"),
        REGISTER_TEST("2", "Triangle", TriangleApp, Basics, Basics, "Triangle"),
        REGISTER_TEST("3", "Dynamic rendering", TriangleDynRenderApp, Basics, Basics, "Dynamic rendering"),
        REGISTER_TEST("4", "UBO", UBOApp, Basics, Basics, "Uniform buffer (UBO)"),
        REGISTER_TEST("5", "Texture", TexturedApp, Basics, Materials, "Texture sampling"),

        REGISTER_TEST("gl1", "TriangleApp", Original::TriangleApp, Original, Basics, "Triangle"),
        REGISTER_TEST("gl2", "SquareApp", Original::SquareApp<false>, Original, Basics, "Square"),
        REGISTER_TEST("gl3", "SimpleCameraApp", Original::PrimitiveScene<Original::SceneKind::Camera>, Original, Basics, "Simple camera"),
        REGISTER_TEST("gl4", "TextureApp", Original::PrimitiveScene<Original::SceneKind::Texture>, Original, Materials, "Texture mapping"),
        REGISTER_TEST("gl5", "TinyObjLoader", Original::LoaderApp<true>, Original, Geometry, "TinyObj model loader"),
        REGISTER_TEST("6", "AssimpLoader", Original::LoaderApp<false>, Original, Geometry, "Assimp model loader"),
        REGISTER_TEST("7", "SceneSystem", Original::SceneSystemApp, Original, Scenes, "Scene system"),
        REGISTER_TEST("8", "Skybox", Original::PrimitiveScene<Original::SceneKind::Skybox>, Original, Scenes, "Skybox"),
        REGISTER_TEST("9", "BinaryShadersSquad", Original::SquareApp<true>, Original, Basics, "Shader binaries"),
        REGISTER_TEST("10", "MainSandbox", Original::PrimitiveScene<Original::SceneKind::Sandbox>, Original, Scenes, "Main sandbox"),
        REGISTER_TEST("11", "ShaderEnv", Original::ShaderEnvApp, Original, Materials, "Shader environment"),
        REGISTER_TEST("12", "UBOTestApp", Original::PrimitiveScene<Original::SceneKind::Uniforms>, Original, Basics, "Uniform buffers"),
        REGISTER_TEST("13", "LearnOpenGLCurrent", LearnOpenGLCurrentApp, LearnOpenGL, Basics, "Camera and lighting"),
        REGISTER_TEST("14", "LearnOpenGLBlending", LearnOpenGLColorBlendingApp, LearnOpenGL, Materials, "Color blending"),
        REGISTER_TEST("15", "LearnOpenGLCullFace", LearnOpenGLCullFaceApp, LearnOpenGL, Geometry, "Face culling"),
        REGISTER_TEST("16", "LearnOpenGLFramebuffers", LearnOpenGLFramebuffersApp, LearnOpenGL, Post, "Framebuffers"),
        REGISTER_TEST("17", "LearnOpenGLLighting", LearnOpenGLLightingApp, LearnOpenGL, Lighting, "Lighting"),
        REGISTER_TEST("18", "LearnOpenGLSkybox", LearnOpenGLSkyboxApp, LearnOpenGL, Scenes, "Skybox"),
        REGISTER_TEST("19", "LearnOpenGLStencil", LearnOpenGLStencilApp, LearnOpenGL, Geometry, "Stencil testing"),
        REGISTER_TEST("20", "LearnOpenGL - environment mapping", LearnOpenGLEnvironmentApp, LearnOpenGL, Materials, "Environment mapping"),
        REGISTER_TEST("21", "LearnOpenGL - advanced data", LearnOpenGLAdvancedDataApp, LearnOpenGL, Basics, "Advanced data"),
        REGISTER_TEST("22", "LearnOpenGL - advanced GLSL", LearnOpenGLAdvancedGLSLApp, LearnOpenGL, Basics, "Advanced GLSL"),
        REGISTER_TEST("23", "LearnOpenGL - geometry shader", LearnOpenGLGeometryShaderApp, LearnOpenGL, Geometry, "Geometry shader"),
        REGISTER_TEST("24", "LearnOpenGL - instancing", LearnOpenGLInstancingApp, LearnOpenGL, Geometry, "Instancing"),
        REGISTER_TEST("25", "LearnOpenGL - anti aliasing", LearnOpenGLAntiAliasingApp, LearnOpenGL, Post, "Anti-aliasing (MSAA)"),
        REGISTER_TEST("26", "LearnOpenGL - advanced lighting", LearnOpenGLAdvancedLightingApp, LearnOpenGL, Lighting, "Advanced lighting"),
        REGISTER_TEST("27", "LearnOpenGL - gamma correction", LearnOpenGLGammaCorrectionApp, LearnOpenGL, Lighting, "Gamma correction"),
        REGISTER_TEST("28", "LearnOpenGL - shadow mapping", LearnOpenGLShadowMappingApp, LearnOpenGL, Shadows, "Shadow mapping"),
        REGISTER_TEST("29", "LearnOpenGL - point shadows", LearnOpenGLPointShadowsApp, LearnOpenGL, Shadows, "Point shadows"),
        REGISTER_TEST("33", "LearnOpenGL - normal mapping", LearnOpenGLNormalMappingApp, LearnOpenGL, Materials, "Normal mapping"),
        REGISTER_TEST("34", "LearnOpenGL - parallax mapping", LearnOpenGLParallaxMappingApp, LearnOpenGL, Materials, "Parallax mapping"),
        REGISTER_TEST("35", "LearnOpenGL - PBR lighting", LearnOpenGLPBRLightingApp, LearnOpenGL, Lighting, "PBR lighting"),
        REGISTER_TEST("36", "LearnOpenGL - PBR image-based lighting", LearnOpenGLPBRIBLApp, LearnOpenGL, Lighting, "PBR image-based lighting", {8, 8}),
        REGISTER_TEST("37", "LearnOpenGL - text rendering", LearnOpenGLTextRenderingApp, LearnOpenGL, Diagnostics, "Text rendering"),
        REGISTER_TEST("38", "LearnOpenGL - Breakout", LearnOpenGLBreakoutApp, LearnOpenGL, Games, "Breakout"),
        REGISTER_TEST("39", "LearnOpenGL - weighted OIT", LearnOpenGLWeightedOITApp, LearnOpenGL, Materials, "Weighted OIT"),
        REGISTER_TEST("74", "LearnOpenGL - scene graph and frustum culling", LearnOpenGLSceneGraphApp, LearnOpenGL, Scenes, "Scene graph and frustum culling"),
        REGISTER_TEST("75", "LearnOpenGL - CPU heightmap", LearnOpenGLHeightmapApp, LearnOpenGL, Geometry, "CPU heightmap"),
        REGISTER_TEST("76", "LearnOpenGL - compute image", LearnOpenGLComputeImageApp, LearnOpenGL, Compute, "Compute image", {8, 8}),
        REGISTER_TEST("77", "LearnOpenGL - physically based bloom", LearnOpenGLPhysBloomApp, LearnOpenGL, Post, "Physically based bloom"),
        REGISTER_TEST("78", "LearnOpenGL - LTC area lights", LearnOpenGLAreaLightsApp, LearnOpenGL, Lighting, "LTC area lights"),
        REGISTER_TEST("79", "LearnOpenGL - skeletal animation", LearnOpenGLSkeletalAnimationApp, LearnOpenGL, Animation, "Skeletal animation"),

        REGISTER_TEST("30", "OGLDevAppBase", OGLDevAppBase, OGLDev, Basics, "OGLDev base scene"),
        REGISTER_TEST("31", "OGLDev skeletal animation", OGLDevSkeletalApp, OGLDev, Animation, "Skeletal animation"),
        REGISTER_TEST("32", "OGLDev 39 - silhouette detection", OGLDevSilhouetteApp, OGLDev, Geometry, "Silhouette detection"),
        REGISTER_TEST("40", "OGLDev 30 - basic tessellation", OGLDevTessellationApp, OGLDev, Geometry, "Basic tessellation"),
        REGISTER_TEST("41", "OGLDev 31 - PN triangles", OGLDevPNTrianglesApp, OGLDev, Geometry, "PN triangles"),
        REGISTER_TEST("42", "OGLDev 33 - instanced rendering", OGLDevInstancingApp, OGLDev, Geometry, "Instanced rendering"),
        REGISTER_TEST("43", "OGLDev 35 - deferred G-buffer", OGLDevDeferred35App, OGLDev, Lighting, "Deferred G-buffer"),
        REGISTER_TEST("44", "OGLDev 36 - deferred lighting", OGLDevDeferred36App, OGLDev, Lighting, "Deferred lighting"),
        REGISTER_TEST("45", "OGLDev 37 - stencil light volumes", OGLDevDeferred37App, OGLDev, Lighting, "Stencil light volumes"),
        REGISTER_TEST("46", "OGLDev 41 - object motion blur", OGLDevMotionBlur41App, OGLDev, Post, "Object motion blur"),
        REGISTER_TEST("47", "OGLDev 42 - shadow PCF", OGLDevPCF42App, OGLDev, Shadows, "Shadow PCF"),
        REGISTER_TEST("48", "OGLDev 43 - point light shadows", OGLDevPointShadow43App, OGLDev, Shadows, "Point light shadows"),
        REGISTER_TEST("49", "OGLDev 45 - screen space ambient occlusion", OGLDevSSAO45App, OGLDev, Shadows, "SSAO"),
        REGISTER_TEST("53", "OGLDev 46 - SSAO depth reconstruction", OGLDevSSAO46App, OGLDev, Shadows, "SSAO depth reconstruction"),
        REGISTER_TEST("54", "OGLDev 47 - directional shadow mapping", OGLDevDirectionalShadow47App, OGLDev, Shadows, "Directional shadow mapping"),
        REGISTER_TEST("55", "OGLDev 48 - scene controls", OGLDevTweakUI48App, OGLDev, Basics, "Scene controls"),
        REGISTER_TEST("56", "OGLDev 49 - cascaded shadow mapping", OGLDevCascadedShadow49App, OGLDev, Shadows, "Cascaded shadow maps"),
        REGISTER_TEST("57", "OGLDev video 51 - quad tessellation", OGLDevQuadTessellation51App, OGLDev, Geometry, "Quad tessellation"),
        REGISTER_TEST("58", "OGLDev video 53 - vertex pulling", OGLDevVertexPulling53App, OGLDev, Geometry, "Vertex pulling"),
        REGISTER_TEST("59", "OGLDev video 54 - endless grid", OGLDevEndlessGrid54App, OGLDev, Geometry, "Endless grid"),
        REGISTER_TEST("60", "OGLDev video 55 - GLM camera", OGLDevGLMCamera55App, OGLDev, Basics, "GLM camera"),
        REGISTER_TEST("61", "OGLDev video 56 - panorama to cubemap", OGLDevCubemap56App, OGLDev, Materials, "Panorama to cubemap"),
        REGISTER_TEST("62", "OGLDev video 57 - compute particles", OGLDevComputeParticles57App, OGLDev, Compute, "Compute particles", {128, 1}),
        REGISTER_TEST("63", "OGLDev video 58 - indirect rendering", OGLDevIndirectRendering58App, OGLDev, Geometry, "Indirect rendering"),
        REGISTER_TEST("64", "OGLDev video 59 - bindless textures", OGLDevBindlessTextures59App, OGLDev, Materials, "Bindless textures"),
        REGISTER_TEST("65", "OGLDev video 60 - Fresnel environment", OGLDevFresnel60App, OGLDev, Materials, "Fresnel environment"),
        REGISTER_TEST("66", "OGLDev video 61 - compute cloth", OGLDevComputeCloth61App, OGLDev, Compute, "Compute cloth", {8, 8}),
        REGISTER_TEST("67", "OGLDev video 62 - SSAO", OGLDevSSAOVideo62App, OGLDev, Shadows, "SSAO"),
        REGISTER_TEST("68", "OGLDev video 63 - HDR tone mapping", OGLDevHDR63App, OGLDev, Post, "HDR tone mapping", {256, 1}, {16, 16}),
        REGISTER_TEST("69", "OGLDev video 64 - PBR glTF", OGLDevPBR64App, OGLDev, Materials, "PBR glTF"),
        REGISTER_TEST("70", "OGLDev video 65 - clearcoat", OGLDevClearcoat65App, OGLDev, Materials, "Clearcoat"),
        REGISTER_TEST("72", "OGLDev video 66 - bloom", OGLDevBloom66App, OGLDev, Post, "Bloom"),
        REGISTER_TEST("73", "OGLDev video 67 - projected textures", OGLDevProjectedTexture67App, OGLDev, Materials, "Projected textures"),
        REGISTER_TEST("50", "TicTacToe", Original::TicTacToeApp, Original, Games, "Tic-tac-toe"),
        REGISTER_TEST("51", "Match2", Original::Match2App, Original, Games, "Match 2"),
        REGISTER_TEST("52", "Isometric", Original::IsometricApp, Original, Scenes, "Isometric scene"),
        REGISTER_TEST("71", "SpidexEngineApp", Original::SpidexEngineApp, Original, Games, "Spidex Engine"),
        REGISTER_TEST("85", "Game", GameApp, Original, Games, "Pulse range"),
        REGISTER_TEST("80", "DebugDraw", DebugDrawApp, Tools, Diagnostics, "Debug draw"),
        REGISTER_TEST("81", "GfxBenchmark - Bistro", GfxBenchmark, Tools, Scenes, "Bistro benchmark"),
        REGISTER_TEST("82", "Compute - Cooperative Vector", VectorProductApp, Tools, Compute, "Cooperative Vector", {64, 1}),
        REGISTER_TEST("83", "Scene Renderer - Sun Court", SunCourtApp, Tools, Scenes, "Sun Court"),
        REGISTER_TEST("84", "Scene Renderer - glTF Viewer", GltfViewerApp, Tools, Scenes, "glTF Viewer"),
    };
#undef REGISTER_TEST

    class TestRunner
    {
      public:
        inline static GltfViewerApp::Options viewer;
        inline static float gameShadows = 1.f;
        inline static Capture::Options capture;
        inline static Capture::RenderDocOptions renderDoc;
        inline static Capture::CameraOptions camera;
        inline static Benchmark::Options benchmark;
        inline static bool visualTest{}, passes{}, memory{}, pipelines{}, draws{}, buffers{}, history{}, graph{}, sync{}, syncPairs{}, lifetimes{};
        inline static ResourceInspector::Selection resource;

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

        static int Run(const TestEntry& test, int frames, int inFlight, bool hideUi)
        {
            std::cout << "Running " << test.key << " - " << test.title << std::endl;
            auto app = test.key == "84" ? std::make_shared<GltfViewerApp>(test.title, frames, viewer)
                     : test.key == "85" ? std::make_shared<GameApp>(test.title, frames, gameShadows)
                                       : test.make(test.title, frames);
            app->configureCapture(capture, test.key, renderDoc);
            app->inspect(resource);
            if (passes)
                app->showPasses();
            if (memory)
                app->showMemory();
            if (pipelines)
                app->showPipelines();
            if (draws)
                app->showDraws();
            if (buffers)
                app->showBuffers();
            if (history)
                app->showHistory(resource.name);
            if (graph)
                app->showGraph(resource.name);
            if (lifetimes)
                app->showLifetimes(resource.name);
            if (sync)
                app->showSync(resource.name, syncPairs);
            if (visualTest)
                app->configureVisualTest(capture.fps);
            if (!benchmark.csv.empty())
                app->configureBenchmark(benchmark, capture.fps);
            if (auto status = app->configureCamera(camera, test.key, capture.fps); !status)
            {
                std::cerr << status.error().message << '\n';
                return EXIT_FAILURE;
            }
            if (hideUi)
                app->hideUi();
            if (inFlight == 1)
                app->useSingleFrame();
            return app->Run(std::format("{} - {}", test.key, test.title));
        }

        static int Browse(int frames, int inFlight, bool hideUi, bool inspector)
        {
            Browser::Catalog catalog(tests);
            const auto directory = environmentVariable(L"LOCALAPPDATA");
            const auto path = std::filesystem::path(directory) / "Eugenix" / "VulkanSandbox" / "favorites.txt";
            if (!directory.empty())
                catalog.load(path);

            for (;;)
            {
                const TestEntry* chosen{};
                {
                    Browser::SampleBrowser browser(catalog, directory.empty() ? std::filesystem::path{} : path, inspector);
                    inspector = false;
                    browser.setFrameLimit(frames);
                    browser.configureCapture(capture, "browser", renderDoc);
                    if (inFlight == 1)
                        browser.useSingleFrame();
                    if (const int result = browser.Run("Sample Browser"))
                        return result;
                    chosen = browser.selection();
                }
                if (!chosen)
                    return 0;

                // Only one window, ImGui context and Vulkan device exist at a time.
                catalog.message.clear();
                if (Run(*chosen, frames, inFlight, hideUi))
                    catalog.message = std::format("Could not run {}. See console for details.", chosen->label);
            }
        }

        static int Menu(int frames, int inFlight, bool hideUi)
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
                int result = Run(*chosen, frames, inFlight, hideUi);
                std::cout << "\nApp exit with code - " << result << "\n\n";
            }
        }
    };
} // namespace

int main(int argc, char** argv)
{
    if (argc > 1 && std::string_view(argv[1]) == "--compare-png")
        return Visual::compareFiles(argc, argv);
    if (argc == 2 && (std::string_view(argv[1]) == "--list" || std::string_view(argv[1]) == "--list-all"))
    {
        TestRunner::List(std::string_view(argv[1]) == "--list");
        return 0;
    }

    bool hideUi = false;
    int frames = 0;
    int inFlight = Swapchain::MAX_FRAMES_IN_FLIGHT;
    int next = 1;
    const TestEntry* test = nullptr;
    const std::string_view first = argc > 1 ? argv[1] : "";
    const bool inspector = first == "--gpu";
    const bool browser = argc == 1 || first == "--browser" || inspector ||
                         first == "--renderdoc" || first == "--renderdoc-open";
    if (first == "--browser" || first == "--console" || inspector)
        ++next;
    else if (!browser && next < argc && first != "--frames" && first != "--frames-in-flight" && first != "--no-ui")
    {
        if (std::string_view(argv[next]) == "--sample")
            ++next;
        if (next == argc || !(test = TestRunner::Find(argv[next++])))
        {
            std::cerr << "Missing or unknown test. Use --list-all.\n";
            return 2;
        }
    }
    auto& capture = TestRunner::capture;
    auto& camera = TestRunner::camera;
    auto& benchmark = TestRunner::benchmark;
    auto& renderDoc = TestRunner::renderDoc;
    bool hasWarmup = false;
    bool hasShotFrame = false, hasStartFrame = false;
    while (next < argc)
    {
        std::string_view key = argv[next++];
        if (key == "--renderdoc" || key == "--renderdoc-open")
        {
            renderDoc.enabled = true;
            renderDoc.open |= key == "--renderdoc-open";
            continue;
        }
        if (key == "--grid" || key == "--spin" || key == "--no-instancing" || key == "--cpu-culling" ||
            key == "--no-bindless" || key == "--hiz" || key == "--temporal-hiz" || key == "--lod" ||
            key == "--lod-smooth" || key == "--shadow-lod" || key == "--shadow-cache" ||
            key == "--shadow-split" || key == "--csm" || key == "--csm-view" || key == "--pcss" ||
            key == "--physical-sky" || key == "--sky-no-disc" || key == "--night" || key == "--link-panels" ||
            key == "--auto-exposure" || key == "--exposure-trace" || key == "--drs-trace" ||
            key == "--bloom" || key == "--lens-effects" || key == "--bloom-view" ||
            key == "--dof" || key == "--dof-view" || key == "--bokeh-hex" || key == "--motion-blur" ||
            key == "--clouds" || key == "--cloud-no-shadows" ||
            key == "--ibl" || key == "--ibl-no-sky" || key == "--probe-room" || key == "--ssr" || key == "--ssr-view" ||
            key == "--ssr-spatial" || key == "--ssr-temporal" || key == "--ssr-camera-only" ||
            key == "--volumetrics" || key == "--volume-no-shadows" || key == "--god-rays" ||
            key == "--contact-shadows" || key == "--contact-view" ||
            key == "--gtao" || key == "--gtao-view" || key == "--gtao-spatial" ||
            key == "--terrain" || key == "--terrain-lod-view" || key == "--terrain-stream" || key == "--terrain-horizon" ||
            key == "--grove" || key == "--impostors" || key == "--forest" ||
            key == "--biomes" || key == "--biome-view" || key == "--water" || key == "--water-reflection-cpu" ||
            key == "--buoyancy" || key == "--boat-collisions" || key == "--boat-autopilot" || key == "--boat-traffic" ||
            key == "--grass" || key == "--foliage" || key == "--wind" ||
            key == "--rain" || key == "--wet" || key == "--open-roof" || key == "--droplets" ||
            key == "--ssgi" || key == "--ssgi-view" || key == "--ssgi-spatial" ||
            key == "--motion-view" || key == "--taa" || key == "--taa-weights")
        {
            if (!test || test->key != "84")
            {
                std::cerr << "Use " << key << " with sample 84.\n";
                return 2;
            }
            TestRunner::viewer.exposure.automatic |= key == "--auto-exposure" || key == "--exposure-trace";
            TestRunner::viewer.traceExposure |= key == "--exposure-trace";
            TestRunner::viewer.traceResolution |= key == "--drs-trace";
            auto& dof = TestRunner::viewer.dof;
            TestRunner::viewer.blur.shutter.enabled |= key == "--motion-blur";
            dof.enabled |= key == "--dof" || key == "--dof-view" || key == "--bokeh-hex";
            dof.visualize |= key == "--dof-view";
            dof.hexagonal |= key == "--bokeh-hex";
            auto& bloom = TestRunner::viewer.bloom;
            bloom.enabled |= key == "--bloom" || key == "--lens-effects" || key == "--bloom-view";
            bloom.lens |= key == "--lens-effects";
            bloom.preview |= key == "--bloom-view";
            TestRunner::viewer.clouds |= key == "--clouds" || key == "--cloud-no-shadows";
            TestRunner::viewer.noCloudShadows |= key == "--cloud-no-shadows";
            TestRunner::viewer.night |= key == "--night";
            TestRunner::viewer.linkPanels |= key == "--link-panels";
            TestRunner::viewer.physicalSky |= key == "--physical-sky" || key == "--sky-no-disc" ||
                                              TestRunner::viewer.clouds || TestRunner::viewer.night;
            TestRunner::viewer.hideSun |= key == "--sky-no-disc";
            TestRunner::viewer.ibl |= key == "--ibl" || key == "--ibl-no-sky";
            TestRunner::viewer.hideSky |= key == "--ibl-no-sky";
            TestRunner::viewer.probeRoom |= key == "--probe-room";
            TestRunner::viewer.openRoof |= key == "--open-roof";
            TestRunner::viewer.wet |= key == "--wet";
            if (key == "--terrain" || key == "--terrain-lod-view" || key == "--terrain-stream" ||
                key == "--terrain-horizon")
            {
                auto& viewer = TestRunner::viewer;
                if (!viewer.terrain)
                    viewer.terrain.emplace();
                auto& terrain = *viewer.terrain;
                if (key == "--terrain-horizon" && !terrain.horizon)
                {
                    terrain.horizon = true;
                    terrain.shading.distanceFog = .06f;
                }
                terrain.streaming |= key == "--terrain-stream" || terrain.horizon;
                if (key == "--terrain-lod-view")
                {
                    viewer.terrain->showLod = true;
                    if (!viewer.lodPixels)
                        viewer.lodPixels = 2.f;
                }
            }
            if (key == "--boat-traffic")
                TestRunner::viewer.enableTraffic();
            if (key == "--water" || key == "--water-reflection-cpu" ||
                key == "--buoyancy" || key == "--boat-collisions" || key == "--boat-autopilot")
            {
                TestRunner::viewer.enableWater();
                auto& motion = TestRunner::viewer.buoyancy;
                TestRunner::viewer.autopilot |= key == "--boat-autopilot";
                motion.enabled |= key == "--buoyancy" || key == "--boat-collisions" || key == "--boat-autopilot";
                motion.collisions |= key == "--boat-collisions";
                if (key == "--water-reflection-cpu")
                    TestRunner::viewer.terrain->shading.gpuWater = false;
            }
            if (key == "--forest" || key == "--biomes" || key == "--biome-view")
                TestRunner::viewer.enableForest(key != "--forest", key == "--biome-view");
            if (key == "--impostors")
            {
                auto& grove = TestRunner::viewer.enableGrove();
                if (grove.impostorPixels == 0.f)
                    grove.impostorPixels = 128.f;
            }
            if (key == "--grove")
                TestRunner::viewer.enableGrove();
            if (key == "--grass" && !TestRunner::viewer.grass)
                TestRunner::viewer.grass.emplace();
            TestRunner::viewer.foliage |= key == "--foliage";
            TestRunner::viewer.wind |= key == "--wind";
            TestRunner::viewer.rain |= key == "--rain";
            TestRunner::viewer.droplets.enabled |= key == "--droplets";
            TestRunner::viewer.ssr |= key == "--ssr";
            TestRunner::viewer.ssrView |= key == "--ssr-view";
            using SSRFilter = decltype(TestRunner::viewer.ssrFilter);
            if (key == "--ssr-spatial")
                TestRunner::viewer.ssrFilter = SSRFilter::Spatial;
            if (key == "--ssr-temporal" || key == "--ssr-camera-only" || key == "--motion-view")
                TestRunner::viewer.ssrFilter = SSRFilter::Temporal;
            TestRunner::viewer.cameraOnly |= key == "--ssr-camera-only";
            TestRunner::viewer.motionView |= key == "--motion-view";
            TestRunner::viewer.volume.godRays |= key == "--god-rays";
            TestRunner::viewer.volumetrics |= key == "--volumetrics" || key == "--volume-no-shadows" || key == "--god-rays";
            if (key == "--volume-no-shadows")
                TestRunner::viewer.volume.shadows = false;
            TestRunner::viewer.contacts |= key == "--contact-shadows" || key == "--contact-view";
            TestRunner::viewer.contactView |= key == "--contact-view";
            TestRunner::viewer.gtao |= key == "--gtao" || key == "--gtao-view" || key == "--gtao-spatial";
            TestRunner::viewer.ssgi |= key == "--ssgi" || key == "--ssgi-view" || key == "--ssgi-spatial";
            TestRunner::viewer.gtaoView |= key == "--gtao-view";
            TestRunner::viewer.ssgiView |= key == "--ssgi-view";
            TestRunner::viewer.gtaoSpatial |= key == "--gtao-spatial";
            TestRunner::viewer.ssgiSpatial |= key == "--ssgi-spatial";
            TestRunner::viewer.taa |= key == "--taa" || key == "--taa-weights";
            TestRunner::viewer.taaWeights |= key == "--taa-weights";
            TestRunner::viewer.grid |= key == "--grid";
            TestRunner::viewer.spin |= key == "--spin";
            TestRunner::viewer.shadowCache |= key == "--shadow-cache" || key == "--shadow-split";
            TestRunner::viewer.shadowSplit |= key == "--shadow-split";
            TestRunner::viewer.csm |= key == "--csm" || key == "--csm-view";
            TestRunner::viewer.csmView |= key == "--csm-view";
            TestRunner::viewer.noInstancing |= key == "--no-instancing";
            TestRunner::viewer.cpuCulling |= key == "--cpu-culling";
            TestRunner::viewer.noBindless |= key == "--no-bindless";
            TestRunner::viewer.hiZ |= key == "--hiz";
            TestRunner::viewer.temporalHiZ |= key == "--temporal-hiz";
            TestRunner::viewer.smoothLod |= key == "--lod-smooth";
            if ((key == "--lod" || key == "--lod-smooth") && !TestRunner::viewer.lodPixels)
                TestRunner::viewer.lodPixels = 1.f;
            if (key == "--pcss" && !TestRunner::viewer.pcssRadius)
                TestRunner::viewer.pcssRadius = TestRunner::viewer.defaultRadius;
            if (key == "--shadow-lod" && !TestRunner::viewer.shadowTexels)
                TestRunner::viewer.shadowTexels = 1.f;
            continue;
        }
        if (key == "--sync" || key == "--sync-pairs")
        {
            TestRunner::sync = true;
            TestRunner::syncPairs = key == "--sync-pairs";
            continue;
        }
        if (key == "--lifetimes")
        {
            TestRunner::lifetimes = true;
            continue;
        }
        if (key == "--graph")
        {
            TestRunner::graph = true;
            continue;
        }
        if (key == "--history")
        {
            TestRunner::history = true;
            continue;
        }
        if (key == "--buffers")
        {
            TestRunner::buffers = true;
            continue;
        }
        if (key == "--draws")
        {
            TestRunner::draws = true;
            continue;
        }
        if (key == "--pipelines")
        {
            TestRunner::pipelines = true;
            continue;
        }
        if (key == "--memory")
        {
            TestRunner::memory = true;
            continue;
        }
        if (key == "--passes" || key == "--timeline")
        {
            TestRunner::passes = true;
            continue;
        }
        if (key == "--visual-test")
        {
            TestRunner::visualTest = true;
            continue;
        }
        if (key == "--camera-loop")
        {
            camera.loop = true;
            continue;
        }
        if (key == "--no-ui")
        {
            hideUi = true;
            continue;
        }
        if (next == argc)
            return 2;
        std::string_view value = argv[next++];
        if (key == "--emissive-strength")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 16.f))
            {
                std::cerr << "Use 84 --emissive-strength 0..16.\n";
                return 2;
            }
            TestRunner::viewer.emission.strength = strength;
            continue;
        }
        if (key == "--leaf-transmission" || key == "--leaf-thickness")
        {
            const bool thickness = key == "--leaf-thickness";
            const float lo = thickness ? .1f : 0.f;
            const float hi = thickness ? 4.f : 1.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= lo && number <= hi))
            {
                std::cerr << "Use 84 " << key << " " << lo << ".." << hi << ".\n";
                return 2;
            }
            auto& leaf = TestRunner::viewer.leaves;
            (thickness ? leaf.thickness : leaf.transmission) = number;
            continue;
        }
        if (key == "--water-reflection-updates")
        {
            if (!test || test->key != "84" || (value != "adaptive" && value != "always"))
            {
                std::cerr << "Use 84 --water-reflection-updates adaptive|always.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableWater();
            viewer.terrain->shading.adaptiveWater = value == "adaptive";
            continue;
        }
        if (key == "--water-scheduling")
        {
            if (!test || test->key != "84" || (value != "staggered" && value != "independent"))
            {
                std::cerr << "Use 84 --water-scheduling staggered|independent.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableWater();
            viewer.terrain->shading.staggerWater = value == "staggered";
            continue;
        }
        if (key == "--water-resolution")
        {
            if (!test || test->key != "84" || (value != "adaptive" && value != "half" && value != "quarter"))
            {
                std::cerr << "Use 84 --water-resolution adaptive|half|quarter.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableWater();
            using Shading = HeightField::Shading;
            viewer.terrain->shading.waterResolution = value == "adaptive" ? Shading::WaterAdaptive :
                                                      value == "half" ? Shading::WaterHalf : Shading::WaterQuarter;
            continue;
        }
        if (key == "--reflection-interval" || key == "--reflection-reprojection")
        {
            const bool reprojection = key == "--reflection-reprojection";
            const int low = reprojection ? 0 : 1, high = reprojection ? 3 : 16;
            int interval{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), interval);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                interval < low || interval > high)
            {
                std::cerr << "Use 84 " << key << " " << low << ".." << high << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableWater();
            if (reprojection)
                viewer.terrain->shading.reflectionReprojection = interval;
            else
                viewer.terrain->shading.reflectionInterval = interval;
            continue;
        }
        if (key == "--underwater-view")
        {
            if (!test || test->key != "84" || (value != "off" && value != "scene" && value != "tir"))
            {
                std::cerr << "Use 84 --underwater-view off|scene|tir.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableWater();
            viewer.terrain->shading.underwaterView = value == "off" ? 0 : value == "scene" ? 1 : 2;
            continue;
        }
        if (key == "--water-reflection-mode")
        {
            if (!test || test->key != "84" || (value != "planar" && value != "screen"))
            {
                std::cerr << "Use 84 --water-reflection-mode planar|screen.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableWater();
            viewer.terrain->shading.planarWater = value == "planar";
            continue;
        }
        if (key == "--boat-pathfinding" || key == "--boat-grid")
        {
            const bool planner = key == "--boat-pathfinding";
            if (!test || test->key != "84" || (value != "on" && value != "off" && !(planner && value == "hybrid")))
            {
                std::cerr << "Use 84 " << key << (planner ? " on|off|hybrid.\n" : " on|off.\n");
                return 2;
            }
            auto& radar = TestRunner::viewer.radar;
            if (planner)
            {
                radar.pathfinding = value != "off";
                radar.hybrid = value == "hybrid";
            }
            else
                radar.showGrid = value == "on";
            continue;
        }
        if (key == "--boat-reservations")
        {
            if (!test || test->key != "84" || (value != "on" && value != "off" && value != "shared" &&
                                                value != "predictive" && value != "wave" && value != "lookahead" &&
                                                value != "adaptive"))
            {
                std::cerr << "Use 84 --boat-reservations on|off|shared|predictive|wave|lookahead|adaptive.\n";
                return 2;
            }
            auto& traffic = TestRunner::viewer.traffic;
            traffic.reservations = value != "off";
            traffic.adaptive = value == "adaptive";
            traffic.lookahead = value == "lookahead" || traffic.adaptive;
            traffic.greenWave = value == "wave" || traffic.lookahead;
            traffic.predictive = value == "predictive" || traffic.greenWave;
            traffic.sharedPassage = value == "shared" || traffic.predictive;
            continue;
        }
        if (key == "--boat-avoidance" || key == "--boat-colregs" || key == "--boat-turn-control" ||
            key == "--boat-debug" || key == "--boat-pursuit")
        {
            if (!test || test->key != "84" || (value != "on" && value != "off"))
            {
                std::cerr << "Use 84 " << key << " on|off.\n";
                return 2;
            }
            if (key == "--boat-debug")
                TestRunner::viewer.navigationDebug = value == "on";
            else if (key == "--boat-pursuit")
                TestRunner::viewer.traffic.network.pursuit = value == "on";
            else if (key == "--boat-turn-control")
                TestRunner::viewer.traffic.network.turnControl = value == "on";
            else if (key == "--boat-colregs")
                TestRunner::viewer.traffic.colregs = value == "on";
            else
                TestRunner::viewer.avoidance = value == "on";
            continue;
        }
        if (key == "--boat-map")
        {
            if (!test || test->key != "84" || (value != "off" && value != "north" && value != "heading"))
            {
                std::cerr << "Use 84 --boat-map off|north|heading.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.radar.visible = value != "off";
            viewer.radar.northUp = value == "north";
            if (viewer.radar.visible)
            {
                viewer.enableWater();
                viewer.buoyancy.enabled = true;
                if (viewer.boatHud == Eugenix::Vulkan::Tutorial::BoatDashboard::Auto)
                    viewer.boatHud = Eugenix::Vulkan::Tutorial::BoatDashboard::On;
            }
            continue;
        }
        if (key == "--boat-hud")
        {
            if (!test || test->key != "84" || (value != "off" && value != "on" && value != "only"))
            {
                std::cerr << "Use 84 --boat-hud off|on|only.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            using Hud = Eugenix::Vulkan::Tutorial::BoatDashboard;
            viewer.boatHud = value == "off" ? Hud::Off : Hud::On;
            viewer.instrumentsOnly = value == "only";
            if (value != "off")
            {
                viewer.enableWater();
                viewer.buoyancy.enabled = true;
            }
            continue;
        }
        if (key == "--boat-camera")
        {
            if (!test || test->key != "84" || (value != "free" && value != "follow" && value != "chase"))
            {
                std::cerr << "Use 84 --boat-camera free|follow|chase.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            using Rig = Eugenix::Vulkan::Tutorial::BoatCamera;
            viewer.boatCamera.mode = value == "follow" ? Rig::Follow : value == "chase" ? Rig::Chase : Rig::Free;
            if (viewer.boatCamera.mode != Rig::Free)
            {
                viewer.enableWater();
                viewer.buoyancy.enabled = true;
            }
            continue;
        }
        {
            auto& viewer = TestRunner::viewer;
            auto& motion = viewer.buoyancy;
            using Radar = Eugenix::Vulkan::Tutorial::BoatRadar::Settings;
            struct Control
            {
                std::string_view name;
                float& setting;
                float low, high;
                bool steering;
            };
            const Control controls[] = {
                {"--boat-draft", motion.draft, .05f, .9f, false},
                {"--wave-response", motion.response, 0.f, 3.f, false},
                {"--water-drag", motion.drag, .1f, 12.f, false},
                {"--boat-throttle", motion.throttle, -1.f, 1.f, true},
                {"--boat-rudder", motion.rudder, -1.f, 1.f, true},
                {"--boat-side-drag", motion.sideDrag, .1f, 20.f, true},
                {"--boat-restitution", motion.restitution, 0.f, 1.f, false},
                {"--boat-map-range", viewer.radar.range, Radar::minimum, Radar::maximum, false},
                {"--boat-ai-speed", viewer.traffic.speed, .05f, .6f, false},
                {"--boat-turn-radius", viewer.traffic.network.turnRadius, 0.f, 2.f, false},
                {"--boat-cruise", viewer.pilotSpeed, .05f, 1.5f, false},
                {"--boat-dock-heading", viewer.radar.dockHeading, 0.f, 360.f, false},
                {"--boat-arrival", viewer.radar.arrival, .02f, .5f, false},
                {"--boat-distance", viewer.boatCamera.distance, .3f, 3.f, false},
                {"--boat-height", viewer.boatCamera.height, .1f, 2.f, false},
                {"--boat-response", viewer.boatCamera.response, 1.f, 16.f, false},
                {"--boat-orbit", viewer.boatCamera.orbit, -180.f, 180.f, false},
            };
            const auto found = std::find_if(std::begin(controls), std::end(controls),
                                            [&](const Control& entry) { return entry.name == key; });
            if (found != std::end(controls))
            {
                const auto& control = *found;
                float number{};
                const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
                if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                    !(number >= control.low && number <= control.high))
                {
                    std::cerr << "Use 84 " << key << " " << control.low << ".." << control.high << ".\n";
                    return 2;
                }
                viewer.enableWater();
                motion.enabled = true;
                motion.steering |= control.steering;
                motion.collisions |= key == "--boat-restitution";
                viewer.radar.dock |= key == "--boat-dock-heading";
                control.setting = number;
                continue;
            }
        }
        if (key == "--water-impact" || key == "--water-current" || key == "--boat-waypoint" ||
            key == "--boat-ai-waypoint" || key == "--boat-channel" || key == "--boat-fairway" || key == "--boat-network")
        {
            const auto parse = [](std::string_view text, float& number)
            {
                const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
                return error == std::errc{} && end == text.data() + text.size() && std::isfinite(number);
            };
            auto& traffic = TestRunner::viewer.traffic;
            if (key == "--boat-network")
            {
                if (!test || test->key != "84" || (value != "demo" && value != "intersection" && value != "corridor") ||
                    traffic.channel.enabled || traffic.network.enabled)
                {
                    std::cerr << "Use 84 --boat-network demo|intersection|corridor without other channel or network options.\n";
                    return 2;
                }
                if (value == "intersection")
                    traffic.network.intersection();
                else if (value == "corridor")
                    traffic.network.corridor();
                else
                    traffic.network.demo();
                traffic.network.enabled = true;
                continue;
            }
            const auto fields = [&](std::initializer_list<float*> numbers)
            {
                auto remaining = numbers.size();
                for (auto part : numbers)
                {
                    const auto comma = value.find(',');
                    const bool last = --remaining == 0;
                    if (last != (comma == std::string_view::npos) || !parse(value.substr(0, comma), *part))
                        return false;
                    if (!last)
                        value.remove_prefix(comma + 1);
                }
                return true;
            };
            if (key == "--boat-fairway")
            {
                using namespace Eugenix::Vulkan::Tutorial;
                BoatNetwork::Link link;
                auto& edge = link.channel;
                if (!test || test->key != "84" || traffic.channel.enabled || traffic.network.links.size() >= BoatNetwork::capacity ||
                    !fields({&edge.a.x, &edge.a.y, &edge.b.x, &edge.b.y, &edge.width, &edge.gap, &link.control.x, &link.control.y}) ||
                    !link.valid())
                {
                    std::cerr << "Use 84 --boat-fairway Ax,Az,Bx,Bz,width,gap,Cx,Cz with a smooth curve "
                                 "(up to 24 links, incompatible with --boat-channel).\n";
                    return 2;
                }
                traffic.network.enabled = true;
                traffic.network.links.push_back(link);
                continue;
            }
            if (key == "--boat-channel")
            {
                Eugenix::Vulkan::Tutorial::BoatChannel channel;
                if (!test || test->key != "84" || traffic.network.enabled ||
                    !fields({&channel.a.x, &channel.a.y, &channel.b.x, &channel.b.y, &channel.width, &channel.gap}) ||
                    !channel.valid())
                {
                    std::cerr << "Use 84 --boat-channel Ax,Az,Bx,Bz,width,gap with length >= 0.4, "
                                 "width 0.2..10 and gap 0..width-0.16.\n";
                    return 2;
                }
                channel.enabled = true;
                TestRunner::viewer.traffic.channel = channel;
                continue;
            }
            size_t vessel{};
            if (key == "--boat-ai-waypoint")
            {
                const auto comma = value.find(',');
                const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), vessel);
                if (!test || test->key != "84" || comma == std::string_view::npos || error != std::errc{} ||
                    end != value.data() + comma || !vessel)
                {
                    std::cerr << "Use 84 --boat-ai-waypoint N,X,Z with a 1-based hull number.\n";
                    return 2;
                }
                value.remove_prefix(comma + 1);
            }
            const auto split = value.find(',');
            glm::vec2 point{};
            if (!test || test->key != "84" || split == std::string_view::npos ||
                !parse(value.substr(0, split), point.x) || !parse(value.substr(split + 1), point.y) ||
                (key == "--water-current" && (std::abs(point.x) > 1.f || std::abs(point.y) > 1.f)))
            {
                std::cerr << "Use 84 " << key << (key == "--water-current" ? " X,Z in -1..1.\n" : " X,Z.\n");
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableWater();
            if (vessel)
            {
                using namespace Eugenix::Vulkan::Tutorial;
                auto& routes = viewer.traffic.routes;
                if ((!routes.contains(vessel - 1) && routes.size() >= BoatTraffic::capacity) ||
                    !routes[vessel - 1].add(point))
                {
                    std::cerr << "Use at most " << BoatTraffic::capacity << " AI routes of "
                              << BoatRoute::capacity << " points each.\n";
                    return 2;
                }
                viewer.enableTraffic();
            }
            else if (key == "--boat-waypoint")
            {
                using namespace Eugenix::Vulkan::Tutorial;
                if (viewer.radar.waypoints.size() >= BoatRoute::capacity)
                {
                    std::cerr << "Use at most " << BoatRoute::capacity << " waypoints.\n";
                    return 2;
                }
                viewer.radar.waypoints.push_back(point);
                viewer.buoyancy.enabled = true;
                if (viewer.boatHud == BoatDashboard::Auto)
                    viewer.boatHud = BoatDashboard::On;
            }
            else if (key == "--water-current")
                viewer.current = point;
            else
                viewer.waterImpact = point;
            continue;
        }
        if (key == "--water-ripples" || key == "--water-splashes" || key == "--boat-wakes" ||
            key == "--bow-waves" || key == "--wake-foam" ||
            key == "--propeller-wash" || key == "--engine-spray")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= 2.f))
            {
                std::cerr << "Use 84 " << key << " 0..2.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableWater();
            if (key == "--boat-wakes")
                viewer.trail = number;
            else if (key == "--bow-waves")
                viewer.bow = number;
            else if (key == "--wake-foam")
                viewer.foam = number;
            else if (key == "--propeller-wash")
                viewer.wash = number;
            else if (key == "--engine-spray")
                viewer.engineSpray = number;
            else if (key == "--water-ripples")
                viewer.ripples = number;
            else
                viewer.splashes = number;
            continue;
        }
        if (key == "--water-exit-drops" || key == "--lens-drain-seconds")
        {
            const bool duration = key == "--lens-drain-seconds";
            const float low = duration ? .25f : 0.f;
            const float high = duration ? 15.f : 1.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= low && number <= high))
            {
                std::cerr << "Use 84 " << key << " " << low << ".." << high << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableWater();
            (duration ? viewer.droplets.drainSeconds : viewer.droplets.exitDrops) = number;
            continue;
        }
        if (key == "--water-level" || key == "--shore-height" || key == "--water-waves" ||
            key == "--water-reflections" || key == "--water-refraction" || key == "--reflection-lod-pixels" ||
            key == "--water-caustics" || key == "--water-scattering" || key == "--underwater-ior" ||
            key == "--water-particles" || key == "--water-particle-speed" || key == "--water-shafts" ||
            key == "--waterline-radius")
        {
            const int index = key == "--water-level" ? 0 : key == "--shore-height" ? 1 :
                              key == "--water-waves" ? 2 : key == "--water-reflections" ? 3 :
                              key == "--water-refraction" ? 4 : key == "--reflection-lod-pixels" ? 5 :
                              key == "--water-caustics" ? 6 : key == "--water-scattering" ? 7 :
                              key == "--underwater-ior" ? 8 : key == "--water-particles" ? 9 :
                              key == "--water-particle-speed" ? 10 : key == "--water-shafts" ? 11 : 12;
            constexpr float low[] = {-2.f, .01f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f};
            constexpr float high[] = {2.f, .5f, 2.f, 1.f, 1.f, 64.f, 3.f, 4.f, 1.6f, 1.f, 4.f, 3.f, .12f};
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= low[index] && number <= high[index]))
            {
                std::cerr << "Use 84 " << key << " " << low[index] << ".." << high[index] << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            auto& water = viewer.enableWater();
            if (index < 3)
                water[index] = number;
            else if (index < 5)
                viewer.terrain->shading.waterOptics[index - 3] = number;
            else if (index == 5)
                viewer.terrain->shading.reflectionPixels = number;
            else if (index < 8)
                viewer.terrain->shading.waterLight[index - 6] = number;
            else if (index == 8)
                viewer.terrain->shading.underwaterIOR = number;
            else if (index == 9)
                viewer.terrain->shading.particleDensity = number;
            else if (index == 10)
                viewer.terrain->shading.particleSpeed = number;
            else if (index == 11)
                viewer.terrain->shading.waterShafts = number;
            else
                viewer.terrain->shading.waterlineRadius = number;
            continue;
        }
        if (key == "--moisture" || key == "--biome-scale")
        {
            const bool scale = key == "--biome-scale";
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= (scale ? .25f : 0.f) && number <= (scale ? 4.f : 1.f)))
            {
                std::cerr << (scale ? "Use 84 --biome-scale 0.25..4.\n" : "Use 84 --moisture 0..1.\n");
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.enableForest(true);
            auto& climate = viewer.terrain->shading.climate;
            (scale ? climate.z : climate.y) = number;
            continue;
        }
        if (key == "--stream-seed")
        {
            uint32_t seed{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), seed);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() || seed > 65535)
            {
                std::cerr << "Use 84 --stream-seed 0..65535.\n";
                return 2;
            }
            auto& terrain = TestRunner::viewer.terrain;
            if (!terrain)
                terrain.emplace();
            terrain->streaming = true;
            terrain->streamSeed = seed;
            continue;
        }
        if (key == "--impostor-pixels")
        {
            float pixels{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), pixels);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(pixels >= 1.f && pixels <= 512.f))
            {
                std::cerr << "Use 84 --impostor-pixels 1..512.\n";
                return 2;
            }
            TestRunner::viewer.enableGrove().impostorPixels = pixels;
            continue;
        }
        if (key == "--tree-count" || key == "--bush-count" || key == "--grove-seed")
        {
            uint32_t number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                number > (key == "--grove-seed" ? 65535u : 256u))
            {
                std::cerr << "Use 84 --tree-count 0..256 --bush-count 0..256 --grove-seed 0..65535.\n";
                return 2;
            }
            auto& grove = TestRunner::viewer.enableGrove();
            if (key == "--grove-seed")
                grove.seed = number;
            else
                (key == "--tree-count" ? grove.trees : grove.bushes).limit = number;
            continue;
        }
        if (key == "--terrain-detail")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 2.f))
            {
                std::cerr << "Use 84 --terrain-detail 0..2.\n";
                return 2;
            }
            auto& terrain = TestRunner::viewer.terrain;
            if (!terrain)
                terrain.emplace();
            terrain->shading.detailStrength = strength;
            continue;
        }
        if (key == "--terrain-material")
        {
            auto& terrain = TestRunner::viewer.terrain;
            if (!terrain)
                terrain.emplace();
            auto& shading = terrain->shading;
            const auto mode = std::ranges::find(shading.names, value);
            if (!test || test->key != "84" || mode == shading.names.end())
            {
                std::cerr << "Use 84 --terrain-material baked|planar|triplanar|weights.\n";
                return 2;
            }
            shading.mode = int(mode - shading.names.begin());
            continue;
        }
        if (key == "--terrain-height" || key == "--grass-slope" || key == "--distance-fog")
        {
            const float limit = key == "--terrain-height" ? 2.f : key == "--distance-fog" ? .5f : 80.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= limit))
            {
                std::cerr << "Use 84 " << key << " 0.." << limit << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            if (!viewer.terrain)
                viewer.terrain.emplace();
            if (key == "--terrain-height")
                viewer.terrain->height = number;
            else if (key == "--distance-fog")
            {
                viewer.terrain->horizon = viewer.terrain->streaming = true;
                viewer.terrain->shading.distanceFog = number;
            }
            else
            {
                if (!viewer.grass)
                    viewer.grass.emplace();
                viewer.grass->maxSlope = number;
            }
            continue;
        }
        if (key == "--grass-density" || key == "--grass-seed" || key == "--grass-height")
        {
            auto& grass = TestRunner::viewer.grass;
            if (!grass)
                grass.emplace();
            const auto parse = [&](auto& number, auto lo, auto hi)
            {
                const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
                return test && test->key == "84" && error == std::errc{} && end == value.data() + value.size() &&
                       number >= lo && number <= hi;
            };
            if (key == "--grass-density" ? !parse(grass->rows, 4u, 32u) :
                key == "--grass-seed" ? !parse(grass->seed, 0u, 65535u) : !parse(grass->height, .25f, 2.f))
            {
                std::cerr << "Use 84 --grass-density 4..32 --grass-seed 0..65535 --grass-height 0.25..2.\n";
                return 2;
            }
            continue;
        }
        if (key == "--wind-material" || key == "--foliage-material")
        {
            int index{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), index);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() || index < 0)
            {
                std::cerr << "Use 84 " << key << " index.\n";
                return 2;
            }
            if (key == "--foliage-material")
                TestRunner::viewer.foliageMaterial = index;
            else
            {
                TestRunner::viewer.windMaterial = index;
                TestRunner::viewer.wind = true;
            }
            continue;
        }
        if (key == "--wind-strength" || key == "--wind-speed" || key == "--wind-azimuth")
        {
            const float lo = key == "--wind-azimuth" ? -180.f : 0.f;
            const float hi = key == "--wind-azimuth" ? 180.f : key == "--wind-speed" ? 4.f : 2.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= lo && number <= hi))
            {
                std::cerr << "Use 84 " << key << " " << lo << ".." << hi << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.wind = true;
            if (key == "--wind-azimuth")
                viewer.windAzimuth = number;
            else if (key == "--wind-speed")
                viewer.windSpeed = number;
            else
                viewer.windStrength = number;
            continue;
        }
        if (key == "--emissive-material")
        {
            int index{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), index);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() || index < -1)
            {
                std::cerr << "Use 84 --emissive-material index (-1 for all materials).\n";
                return 2;
            }
            TestRunner::viewer.emission.material = index;
            continue;
        }
        if (key == "--local-lights")
        {
            using Viewer = Eugenix::Vulkan::Tutorial::GltfViewerApp;
            const auto& modes = Viewer::lightModes;
            const auto found = std::find(std::begin(modes), std::end(modes), value);
            if (!test || test->key != "84" || found == std::end(modes))
            {
                std::cerr << "Use 84 --local-lights off, points, spots or mixed.\n";
                return 2;
            }
            TestRunner::viewer.localLights = Viewer::LightPreset(found - std::begin(modes));
            continue;
        }
        if (key == "--local-intensity")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 4.f))
            {
                std::cerr << "Use 84 --local-intensity in [0, 4].\n";
                return 2;
            }
            TestRunner::viewer.localIntensity = strength;
            continue;
        }
        if (key == "--pom")
        {
            float depth{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), depth);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(depth >= 0.f && depth <= .1f))
            {
                std::cerr << "Use 84 --pom depth in [0, 0.1].\n";
                return 2;
            }
            TestRunner::viewer.parallaxDepth = depth;
            continue;
        }
        if (key == "--pom-shadows" || key == "--local-shadows")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (value == "on" || value == "off")
                strength = value == "on" ? 1.f : 0.f;
            else if (error != std::errc{} || end != value.data() + value.size() || !(strength >= 0.f && strength <= 1.f))
            {
                std::cerr << "Use " << key << " off, on or a strength in [0, 1].\n";
                return 2;
            }
            if (test && test->key == "85" && key == "--local-shadows")
            {
                TestRunner::gameShadows = strength;
                continue;
            }
            if (!test || test->key != "84")
                return 2;
            if (key == "--local-shadows")
                TestRunner::viewer.localShadows = strength;
            else
                TestRunner::viewer.parallaxShadows = strength;
            continue;
        }
        if (key == "--pom-material")
        {
            size_t index{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), index);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size())
            {
                std::cerr << "Use 84 --pom-depth file.png --pom-material index.\n";
                return 2;
            }
            TestRunner::viewer.depthMaterial = index;
            continue;
        }
        if (key == "--anisotropy")
        {
            unsigned af{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), af);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !std::has_single_bit(af) || af > 16)
            {
                std::cerr << "Use 84 --anisotropy 1, 2, 4, 8 or 16.\n";
                return 2;
            }
            TestRunner::viewer.anisotropy = af;
            continue;
        }
        if (key == "--mip-bias")
        {
            float bias{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), bias);
            if (!test || test->key != "84" || (value != "auto" &&
                (error != std::errc{} || end != value.data() + value.size() || !(bias >= -1.f && bias <= 1.f))))
            {
                std::cerr << "Use 84 --mip-bias auto or a value in [-1, 1].\n";
                return 2;
            }
            if (value == "auto")
                TestRunner::viewer.mipBias.reset();
            else
                TestRunner::viewer.mipBias = bias;
            continue;
        }
        if (key == "--specular-aa")
        {
            if (!test || test->key != "84" || (value != "off" && value != "classic" && value != "filtered"))
            {
                std::cerr << "Use 84 --specular-aa off, classic or filtered.\n";
                return 2;
            }
            using Mode = decltype(TestRunner::viewer.specularAA);
            TestRunner::viewer.specularAA = value == "off" ? Mode::Off :
                                            value == "classic" ? Mode::Classic : Mode::Filtered;
            continue;
        }
        if (key == "--probes")
        {
            if (!test || test->key != "84" || (value != "global" && value != "local" && value != "corrected"))
            {
                std::cerr << "Use 84 --probes global, local or corrected.\n";
                return 2;
            }
            using Mode = decltype(TestRunner::viewer.probes)::value_type;
            TestRunner::viewer.probes = value == "global" ? Mode::Global :
                                        value == "local" ? Mode::Local : Mode::Corrected;
            continue;
        }
        if (key == "--cloud-cover" || key == "--cloud-density" || key == "--cloud-speed")
        {
            const float minimum = key == "--cloud-density" ? .001f : 0.f;
            const float maximum = key == "--cloud-density" ? .08f : key == "--cloud-speed" ? 120.f : 1.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [" << minimum << ", " << maximum << "].\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.physicalSky = viewer.clouds = true;
            if (key == "--cloud-cover")
                viewer.cloudCover = number;
            else if (key == "--cloud-speed")
                viewer.cloudSpeed = number;
            else
                viewer.cloudDensity = number;
            continue;
        }
        if (key == "--sun-elevation" || key == "--sun-azimuth")
        {
            const bool elevation = key == "--sun-elevation";
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(elevation ? number >= 0.f && number <= 89.f : number >= -180.f && number <= 180.f))
            {
                std::cerr << "Use 84 --sun-elevation 0..89 or --sun-azimuth -180..180 (degrees).\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            (elevation ? viewer.sunElevation : viewer.sunAzimuth) = number;
            continue;
        }
        if (key == "--ibl-intensity" || key == "--ibl-yaw")
        {
            const bool yaw = key == "--ibl-yaw";
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(yaw ? number >= -180.f && number <= 180.f : number >= .01f && number <= 4.f))
            {
                std::cerr << "Use 84 --ibl-intensity 0.01..4 or --ibl-yaw -180..180 (degrees).\n";
                return 2;
            }
            TestRunner::viewer.ibl = true;
            (yaw ? TestRunner::viewer.yaw : TestRunner::viewer.intensity) = number;
            continue;
        }
        if (key == "--blur-view")
        {
            auto& blur = TestRunner::viewer.blur;
            using View = decltype(blur.view);
            if (!test || test->key != "84" ||
                (value != "scene" && value != "velocity" && value != "tiles" && value != "neighbors"))
            {
                std::cerr << "Use 84 --blur-view scene|velocity|tiles|neighbors.\n";
                return 2;
            }
            blur.shutter.enabled = true;
            blur.view = value == "tiles" ? View::Tiles : value == "neighbors" ? View::Neighbors :
                        value == "velocity" ? View::Velocity : View::Scene;
            continue;
        }
        if (key == "--blur-pairs")
        {
            int pairs{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), pairs);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                pairs < 2 || pairs > 12)
            {
                std::cerr << "Use 84 --blur-pairs in [2, 12].\n";
                return 2;
            }
            auto& shutter = TestRunner::viewer.blur.shutter;
            shutter.enabled = true;
            shutter.pairs = pairs;
            continue;
        }
        if (key == "--shutter-angle" || key == "--blur-radius")
        {
            const bool angle = key == "--shutter-angle";
            const float minimum = angle ? 0.f : 1.f;
            const float maximum = angle ? 360.f : 16.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [" << minimum << ", " << maximum << "].\n";
                return 2;
            }
            auto& shutter = TestRunner::viewer.blur.shutter;
            shutter.enabled = true;
            (angle ? shutter.angle : shutter.radius) = number;
            continue;
        }
        if (key == "--focus-distance" || key == "--dof-pupil" || key == "--dof-radius" || key == "--bokeh-boost")
        {
            const float minimum = key == "--focus-distance" ? .1f : key == "--dof-radius" ? 1.f : 0.f;
            const float maximum = key == "--dof-radius" ? 20.f : key == "--bokeh-boost" ? 2.f : 100.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [" << minimum << ", " << maximum << "].\n";
                return 2;
            }
            auto& dof = TestRunner::viewer.dof;
            dof.enabled = true;
            if (key == "--focus-distance")
            {
                dof.follow = false;
                dof.distance = number;
            }
            else if (key == "--dof-pupil")
                dof.pupil = number;
            else if (key == "--dof-radius")
                dof.radius = number;
            else
                dof.highlights = number;
            continue;
        }
        if (key == "--grade")
        {
            if (!test || test->key != "84" || value.empty() || !TestRunner::viewer.grade.configure(value))
            {
                std::cerr << "Use 84 --grade off, neutral, cinema, golden or noir.\n";
                return 2;
            }
            continue;
        }
        if (key == "--grade-strength")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 1.f))
            {
                std::cerr << "Use 84 --grade-strength 0..1.\n";
                return 2;
            }
            TestRunner::viewer.grade.strength = strength;
            continue;
        }
        if (key == "--bloom-strength" || key == "--bloom-threshold" ||
            key == "--lens-streaks" || key == "--lens-ghosts")
        {
            const float maximum = key == "--bloom-threshold" ? 8.f : key == "--lens-ghosts" ? .25f : .5f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [0, " << maximum << "].\n";
                return 2;
            }
            auto& bloom = TestRunner::viewer.bloom;
            bloom.enabled = true;
            bloom.lens |= key == "--lens-streaks" || key == "--lens-ghosts";
            if (key == "--bloom-strength")
                bloom.strength = number;
            else if (key == "--bloom-threshold")
                bloom.threshold = number;
            else if (key == "--lens-streaks")
                bloom.streaks = number;
            else
                bloom.ghosts = number;
            continue;
        }
        if (key == "--exposure-ev" || key == "--adapt-dark" || key == "--adapt-bright")
        {
            const bool ev = key == "--exposure-ev";
            const float minimum = ev ? -3.f : .1f;
            const float maximum = ev ? 3.f : 10.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [" << minimum << ", " << maximum << "].\n";
                return 2;
            }
            auto& exposure = TestRunner::viewer.exposure;
            exposure.automatic = true;
            if (ev)
                exposure.compensation = number;
            else if (key == "--adapt-dark")
                exposure.darkRate = number;
            else
                exposure.brightRate = number;
            continue;
        }
        if (key == "--shaft-strength")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 2.f))
            {
                std::cerr << "Use 84 --shaft-strength 0..2.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.volumetrics = viewer.volume.godRays = true;
            viewer.volume.shaftStrength = strength;
            continue;
        }
        if (key == "--volume-view")
        {
            if (!test || test->key != "84" ||
                (value != "scatter" && value != "transmittance" && value != "visibility" && value != "local"))
            {
                std::cerr << "Use 84 --volume-view scatter, transmittance, visibility or local.\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            using View = decltype(viewer.volume.view);
            viewer.volumetrics = true;
            viewer.volume.view = value == "scatter" ? View::Scatter :
                                 value == "transmittance" ? View::Transmittance :
                                 value == "local" ? View::Local : View::Visibility;
            if (value == "local" && !viewer.localLights)
                viewer.localLights = decltype(viewer.localLights)::value_type::Mixed;
            continue;
        }
        if (key == "--volume-density" || key == "--volume-range" ||
            key == "--volume-falloff" || key == "--volume-anisotropy" || key == "--volume-local")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float minimum = key == "--volume-range" ? .25f : key == "--volume-anisotropy" ? -.8f : 0.f;
            const float maximum = key == "--volume-range" ? 40.f : key == "--volume-anisotropy" ? .85f :
                                  (key == "--volume-falloff" || key == "--volume-local") ? 4.f : 1.f;
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " " << minimum << ".." << maximum << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.volumetrics = true;
            if (key == "--volume-local")
            {
                viewer.volume.localStrength = number;
                if (number > 0.f && !viewer.localLights)
                    viewer.localLights = decltype(viewer.localLights)::value_type::Mixed;
            }
            else if (key == "--volume-density")
                viewer.volume.density = number;
            else if (key == "--volume-range")
                viewer.volume.range = number;
            else if (key == "--volume-falloff")
                viewer.volume.falloff = number;
            else
                viewer.volume.anisotropy = number;
            continue;
        }
        if (key == "--contact-length" || key == "--contact-thickness" || key == "--contact-strength")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float minimum = key == "--contact-length" ? .01f : key == "--contact-thickness" ? .005f : 0.f;
            const float maximum = key == "--contact-thickness" ? .25f : 1.f;
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " " << minimum << ".." << maximum << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.contacts = true;
            if (key == "--contact-length")
                viewer.contactLength = number;
            else if (key == "--contact-thickness")
                viewer.contactThickness = number;
            else
                viewer.contactStrength = number;
            continue;
        }
        if (key == "--gtao-radius" || key == "--gtao-strength" || key == "--gtao-history")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float minimum = key == "--gtao-radius" ? .02f : 0.f;
            const float maximum = key == "--gtao-radius" ? 3.f : key == "--gtao-history" ? .98f : 1.f;
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " " << minimum << ".." << maximum << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.gtao = true;
            if (key == "--gtao-radius")
                viewer.gtaoRadius = number;
            else if (key == "--gtao-strength")
                viewer.gtaoStrength = number;
            else
                viewer.gtaoHistory = number;
            continue;
        }
        if (key == "--rain-intensity" || key == "--wetness" ||
            key == "--drop-density" || key == "--drop-refraction")
        {
            const float maximum = key == "--drop-refraction" ? 2.f : 1.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " 0.." << maximum << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            if (key == "--drop-density" || key == "--drop-refraction")
            {
                auto& drops = viewer.droplets;
                drops.enabled = true;
                (key == "--drop-density" ? drops.density : drops.refraction) = number;
            }
            else
                (key == "--wetness" ? viewer.wetness : viewer.rainfall) = number;
            continue;
        }
        if (key == "--ssgi-radius" || key == "--ssgi-strength" || key == "--ssgi-history")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float minimum = key == "--ssgi-radius" ? .05f : 0.f;
            const float maximum = key == "--ssgi-radius" ? 6.f : key == "--ssgi-history" ? .98f : 4.f;
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " " << minimum << ".." << maximum << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.ssgi = true;
            if (key == "--ssgi-radius")
                viewer.ssgiRadius = number;
            else if (key == "--ssgi-strength")
                viewer.ssgiStrength = number;
            else
                viewer.ssgiHistory = number;
            continue;
        }
        if (key == "--drs")
        {
            if (!test || test->key != "84" || value.empty() || !TestRunner::viewer.drs.configure(value))
            {
                std::cerr << "Use 84 --drs off or a target FPS in [30, 360].\n";
                return 2;
            }
            continue;
        }
        if (key == "--tsr")
        {
            uint32_t scale{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), scale);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                (scale != 100 && scale != 85 && scale != 75 && scale != 67))
            {
                std::cerr << "Use 84 --tsr 100|85|75|67 (100 selects native TAA).\n";
                return 2;
            }
            TestRunner::viewer.taa = true;
            TestRunner::viewer.tsrScale = scale;
            continue;
        }
        if (key == "--taa-stability")
        {
            if (!test || test->key != "84" || (value != "on" && value != "off"))
            {
                std::cerr << "Use 84 --taa-stability on|off.\n";
                return 2;
            }
            TestRunner::viewer.taa = true;
            TestRunner::viewer.taaStability = value == "on";
            continue;
        }
        if (key == "--taa-sharpness" || key == "--taa-anti-ghost" || key == "--taa-history")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float maximum = key == "--taa-history" ? .98f : 1.f;
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " 0.." << maximum << ".\n";
                return 2;
            }
            auto& viewer = TestRunner::viewer;
            viewer.taa = true;
            if (key == "--taa-sharpness")
                viewer.taaSharpness = number;
            else if (key == "--taa-anti-ghost")
                viewer.taaAntiGhosting = number;
            else
                viewer.taaHistory = number;
            continue;
        }
        if (key == "--pcss-radius")
        {
            float degrees{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), degrees);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(degrees >= .1f && degrees <= 2.f))
            {
                std::cerr << "Use 84 --pcss-radius 0.1..2 (degrees).\n";
                return 2;
            }
            TestRunner::viewer.pcssRadius = degrees;
            continue;
        }
        if (key == "--lod-pixels" || key == "--shadow-lod-texels")
        {
            float pixels{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), pixels);
            if (!test || test->key != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(pixels == 0.f || (pixels >= .01f && pixels <= 64.f)))
            {
                std::cerr << "Use 84 " << key << " 0 (off) or 0.01..64.\n";
                return 2;
            }
            if (key == "--shadow-lod-texels")
                TestRunner::viewer.shadowTexels = pixels;
            else
                TestRunner::viewer.lodPixels = pixels;
            continue;
        }
        if (key == "--inspect" && !value.empty())
        {
            TestRunner::resource.name = value;
            continue;
        }
        if (key == "--scene" || key == "--heightmap" || key == "--splatmap" || key == "--detail-map" ||
            key == "--ibl-hdr" || key == "--pom-depth" ||
            key == "--screenshot" || key == "--video" || key == "--capture-dir" ||
            key == "--camera-record" || key == "--camera-play" || key == "--benchmark-csv")
        {
            // Resolve relative paths before switching to the assets directory.
            std::error_code ec;
            const auto path = std::filesystem::absolute(value, ec);
            if (ec || value.empty())
                return 2;
            if (key == "--splatmap" || key == "--detail-map")
            {
                auto& terrain = TestRunner::viewer.terrain;
                if (!terrain)
                    terrain.emplace();
                auto& file = key == "--splatmap" ? terrain->splatFile : terrain->detailFile;
                if (!test || test->key != "84" || !file.empty())
                {
                    std::cerr << "Use 84 " << key << " file.png.\n";
                    return 2;
                }
                file = key == "--splatmap" && value == "demo" ? std::filesystem::path("demo") : path;
            }
            else if (key == "--heightmap")
            {
                auto& terrain = TestRunner::viewer.terrain;
                if (!test || test->key != "84" || (terrain && !terrain->file.empty()))
                {
                    std::cerr << "Use 84 --heightmap file.png.\n";
                    return 2;
                }
                if (!terrain)
                    terrain.emplace();
                terrain->file = path;
            }
            else if (key == "--ibl-hdr")
            {
                if (!test || test->key != "84" || !TestRunner::viewer.panorama.empty())
                {
                    std::cerr << "Use 84 --ibl-hdr panorama.hdr.\n";
                    return 2;
                }
                TestRunner::viewer.ibl = true;
                TestRunner::viewer.panorama = path;
            }
            else if (key == "--pom-depth")
            {
                if (!test || test->key != "84" || !TestRunner::viewer.depthMap.empty())
                    return 2;
                TestRunner::viewer.depthMap = path;
            }
            else if (key == "--scene")
            {
                if (!test || test->key != "84" || !TestRunner::viewer.file.empty())
                {
                    std::cerr << "Use 84 --scene file.gltf or 84 --scene file.glb.\n";
                    return 2;
                }
                TestRunner::viewer.file = path;
            }
            else if (key == "--benchmark-csv")
                benchmark.csv = path;
            else if (key == "--camera-record")
                camera.record = path;
            else if (key == "--camera-play")
                camera.play = path;
            else if (key == "--capture-dir")
                capture.directory = path;
            else if (key == "--screenshot" && path.extension() == ".png")
                capture.screenshot = path;
            else if (key == "--video" && path.extension() == ".mp4")
                capture.video = path;
            else
            {
                std::cerr << "Use --screenshot file.png or --video file.mp4.\n";
                return 2;
            }
            continue;
        }

        int count{};
        auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), count);
        if (error != std::errc{} || end != value.data() + value.size() || count < 0)
            return 2;
        if (key == "--inspect-mip")
            TestRunner::resource.mip = count;
        else if (key == "--inspect-layer")
            TestRunner::resource.layer = count;
        else if (key == "--frames" && count > 0)
            frames = count;
        else if (key == "--frames-in-flight" && count > 0 && count <= Swapchain::MAX_FRAMES_IN_FLIGHT)
            inFlight = count;
        else if (key == "--fps" && count > 0 && count <= 120)
            capture.fps = count;
        else if (key == "--warmup")
        {
            benchmark.warmup = count;
            hasWarmup = true;
        }
        else if (key == "--camera-warmup")
            camera.warmup = count;
        else if (key == "--renderdoc-frame" && count < INT_MAX)
        {
            renderDoc.enabled = true;
            renderDoc.frame = count;
        }
        else if (key == "--shot-frame")
        {
            capture.shotFrame = count;
            hasShotFrame = true;
        }
        else if (key == "--start-frame")
        {
            capture.startFrame = count;
            hasStartFrame = true;
        }
        else
            return 2;
    }

    const auto& resource = TestRunner::resource;
    if (TestRunner::viewer.physicalSky && (!TestRunner::viewer.panorama.empty() || TestRunner::viewer.yaw != 0.f))
    {
        std::cerr << "Physical sky replaces --ibl-hdr and follows --sun-azimuth instead of --ibl-yaw.\n";
        return 2;
    }
    if (TestRunner::viewer.traceResolution && !TestRunner::viewer.drs.enabled)
    {
        std::cerr << "Use --drs-trace with --drs and a target FPS.\n";
        return 2;
    }
    if (TestRunner::viewer.drs.enabled)
    {
        if (TestRunner::viewer.tsrScale != 100)
        {
            std::cerr << "Choose either --drs or a fixed --tsr scale below 100.\n";
            return 2;
        }
        TestRunner::viewer.taa = true;
    }
    if (TestRunner::viewer.ssgiView &&
        (TestRunner::viewer.volume.debug() || TestRunner::viewer.contactView || TestRunner::viewer.gtaoView ||
         TestRunner::viewer.taaWeights || TestRunner::viewer.motionView || TestRunner::viewer.ssrView ||
         TestRunner::viewer.csmView))
    {
        std::cerr << "Use --ssgi-view without other diagnostic views.\n";
        return 2;
    }
    if (TestRunner::viewer.volume.debug() &&
        (TestRunner::viewer.contactView || TestRunner::viewer.gtaoView || TestRunner::viewer.taaWeights ||
         TestRunner::viewer.motionView || TestRunner::viewer.ssrView || TestRunner::viewer.csmView))
    {
        std::cerr << "Use --volume-view without other diagnostic views.\n";
        return 2;
    }
    if (TestRunner::viewer.parallaxShadows && !TestRunner::viewer.parallaxDepth && TestRunner::viewer.depthMap.empty())
    {
        std::cerr << "--pom-shadows requires --pom or --pom-depth.\n";
        return 2;
    }
    if (TestRunner::viewer.depthMaterial && TestRunner::viewer.depthMap.empty())
    {
        std::cerr << "--pom-material requires --pom-depth.\n";
        return 2;
    }
    if (TestRunner::viewer.contactView &&
        (TestRunner::viewer.gtaoView || TestRunner::viewer.taaWeights || TestRunner::viewer.motionView ||
         TestRunner::viewer.ssrView || TestRunner::viewer.csmView))
    {
        std::cerr << "Use --contact-view without other diagnostic views.\n";
        return 2;
    }
    if (TestRunner::viewer.gtaoView &&
        (TestRunner::viewer.taaWeights || TestRunner::viewer.motionView || TestRunner::viewer.ssrView))
    {
        std::cerr << "Use --gtao-view without --taa-weights, --motion-view or --ssr-view.\n";
        return 2;
    }
    if (TestRunner::viewer.taaWeights && (TestRunner::viewer.motionView || TestRunner::viewer.ssrView))
    {
        std::cerr << "Use --taa-weights without --motion-view or --ssr-view.\n";
        return 2;
    }
    if (TestRunner::viewer.motionView && (TestRunner::viewer.cameraOnly || TestRunner::viewer.ssrView ||
        TestRunner::viewer.ssrFilter != decltype(TestRunner::viewer.ssrFilter)::Temporal))
    {
        std::cerr << "Use --motion-view with motion-enabled temporal SSR and without --ssr-view.\n";
        return 2;
    }
    if (resource.name.empty() && (resource.mip || resource.layer))
        return 2;
    if ((TestRunner::passes || TestRunner::memory || TestRunner::pipelines ||
         TestRunner::draws || TestRunner::buffers || TestRunner::history || TestRunner::graph || TestRunner::sync ||
         TestRunner::lifetimes || !resource.name.empty()) &&
        (!test || hideUi || TestRunner::visualTest || !benchmark.csv.empty() || renderDoc.enabled))
        return 2;

    const bool video = !capture.video.empty(), shot = !capture.screenshot.empty();
    if (TestRunner::visualTest && (!test || !shot || video || !camera.record.empty()))
    {
        std::cerr << "Use SAMPLE --visual-test --screenshot file.png [--shot-frame N].\n";
        return 2;
    }
    if ((hasWarmup && benchmark.csv.empty()) ||
        (!benchmark.csv.empty() && (!test || frames > 1000000 || !benchmark.warmup ||
                                    benchmark.warmup >= unsigned(frames) || video || shot || !camera.record.empty())))
    {
        std::cerr << "Use SAMPLE --benchmark-csv file.csv --frames N --warmup W (1 <= W < N <= 1000000)"
                     " without video, screenshots or camera recording.\n";
        return 2;
    }
    // A diagnostic replay needs the same input, seeds and overlay settings as the original PNG.
    // Keep interactive captures and the timed benchmark path separate.
    if (renderDoc.enabled && (!benchmark.csv.empty() ||
        (TestRunner::visualTest && (renderDoc.frame < 0 || renderDoc.frame != capture.shotFrame))))
    {
        std::cerr << "RenderDoc requires a separate run from --benchmark-csv and matching "
                     "--renderdoc-frame and --shot-frame for --visual-test.\n";
        return 2;
    }
    if (renderDoc.frame >= 0 && (!test || (frames && renderDoc.frame >= frames)))
    {
        std::cerr << "Use SAMPLE --renderdoc-frame N with 0 <= N < frames.\n";
        return 2;
    }
    if (!video && !frames)
    {
        if (shot && capture.shotFrame < INT_MAX)
            frames = capture.shotFrame + 1;
        frames = std::max(frames, renderDoc.frame + 1);
    }
    if ((!camera.record.empty() && (!frames || !camera.play.empty())) ||
        ((!camera.record.empty() || !camera.play.empty()) && !test) ||
        ((camera.loop || camera.warmup) && camera.play.empty()))
    {
        std::cerr << "Select a sample and use --camera-record path --frames N or --camera-play path [--camera-loop] [--camera-warmup N].\n";
        return 2;
    }
    if (((video || shot) && !test) || (hasShotFrame && !shot) || (hasStartFrame && !video) ||
        (video && capture.startFrame >= frames) || (shot && capture.shotFrame >= frames))
    {
        std::cerr << "Capture needs a sample key, --frames for video and frame indices in [0, frames).\n";
        return 2;
    }

    std::error_code ec;
    // Enable the installed implicit layer only in this process, before GLFW probes Vulkan.
    if (renderDoc.enabled && !SetEnvironmentVariableW(L"ENABLE_VULKAN_RENDERDOC_CAPTURE", L"1"))
    {
        std::cerr << "Cannot enable RenderDoc Vulkan layer.\n";
        return EXIT_FAILURE;
    }
    std::filesystem::current_path(SANDBOX_ASSETS, ec);
    if (ec)
    {
        std::cerr << "Cannot open assets directory " << SANDBOX_ASSETS << ": " << ec.message() << '\n';
        return EXIT_FAILURE;
    }
    if (test)
        return TestRunner::Run(*test, frames, inFlight, hideUi);
    return browser ? TestRunner::Browse(frames, inFlight, hideUi, inspector) : TestRunner::Menu(frames, inFlight, hideUi);
}

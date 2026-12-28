#include <functional>

// Tests headers
#include "Tests/0-TriangleApp.h"
#include "Tests/1-SquareApp.h"
#include "Tests/2-SimpleCameraApp.h"
#include "Tests/3-TextureApp.h"
#include "Tests/4.1-TinyObjLoader.h"
#include "Tests/4.2-AssimpLoader.h"
#include "Tests/6-DebugDraw.h"
#include "Tests/7-SceneSystem.h"
#include "Tests/8-Skybox.h"
#include "Tests/10-BinaryShaders.h"
#include "Tests/12-UBOTest.h"

// Games headers
#include "Games/TicTacToeApp.h"
#include "Games/Match2App.h"
#include "Games/IsometricApp.h"

#include "Tests/LearnOpenGLApp-Current.h"
#include "Tests/LearnOpenGLApp-ColorBlending.h"
#include "Tests/LearnOpenGLApp-CullFace.h"
#include "Tests/LearnOpenGLApp-Framebuffers.h"
#include "Tests/LearnOpenGLApp-Lighting.h"
#include "Tests/LearnOpenGLApp-Skybox.h"
#include "Tests/LearnOpenGLApp-Stencil.h"
#include "Tests/LearnOpenGLApp-Environment.h"
#include "Tests/LearnOpenGLApp-AdvancedData.h"
#include "Tests/LearnOpenGLApp-AdvancedGLSL.h"
#include "Tests/LearnOpenGLApp-GeometryShader.h"
#include "Tests/LearnOpenGLApp-Instancing.h"
#include "Tests/LearnOpenGLApp-AntiAliasing.h"
#include "Tests/LearnOpenGLApp-AdvancedLighting.h"
#include "Tests/LearnOpenGLApp-GammaCorrection.h"
#include "Tests/LearnOpenGLApp-ShadowMapping.h"
#include "Tests/LearnOpenGLApp-PointShadows.h"
#include "Tests/LearnOpenGLApp-NormalMapping.h"
#include "Tests/LearnOpenGLApp-ParallaxMapping.h"
#include "Tests/LearnOpenGLApp-PBRLighting.h"
#include "Tests/LearnOpenGLApp-PBRIBL.h"
#include "Tests/LearnOpenGLApp-TextRendering.h"
#include "Tests/LearnOpenGLApp-Breakout.h"
#include "Tests/LearnOpenGLApp-WeightedOIT.h"
#include "Tests/LearnOpenGLApp-SceneGraph.h"
#include "Tests/LearnOpenGLApp-Heightmap.h"
#include "Tests/LearnOpenGLApp-ComputeImage.h"
#include "Tests/LearnOpenGLApp-PhysBloom.h"
#include "Tests/LearnOpenGLApp-AreaLights.h"
#include "Tests/LearnOpenGLApp-SkeletalAnimation.h"

#include "Tests/OGLDevAppBase.h"
#include "Tests/OGLDevAppBase-TryingSkeletal.h"
#include "Tests/39-SilhouetteApp.h"
#include "Tests/30-TessellationApp.h"
#include "Tests/31-PNTrianglesApp.h"
#include "Tests/33-InstancingApp.h"
#include "Tests/35-DeferredShadingApp.h"
#include "Tests/36-DeferredLightingApp.h"
#include "Tests/37-DeferredStencilApp.h"
#include "Tests/41-MotionBlurApp.h"
#include "Tests/42-ShadowPCFApp.h"
#include "Tests/43-PointShadowApp.h"
#include "Tests/45-SSAOApp.h"
#include "Tests/46-SSAODepthApp.h"
#include "Tests/47-DirectionalShadowApp.h"
#include "Tests/48-TweakUIApp.h"
#include "Tests/49-CascadedShadowApp.h"
#include "Tests/51-QuadTessellationApp.h"
#include "Tests/53-VertexPullingApp.h"
#include "Tests/54-EndlessGridApp.h"
#include "Tests/55-GLMCameraApp.h"
#include "Tests/56-CubemapConversionApp.h"
#include "Tests/57-ComputeParticlesApp.h"
#include "Tests/58-IndirectRenderingApp.h"
#include "Tests/59-BindlessTexturesApp.h"
#include "Tests/60-FresnelEnvironmentApp.h"
#include "Tests/61-ComputeClothApp.h"
#include "Tests/62-SSAOVideoApp.h"
#include "Tests/63-HDRToneMappingApp.h"
#include "Tests/64-PBRGLTFApp.h"
#include "Tests/65-ClearcoatApp.h"
#include "Tests/66-BloomApp.h"
#include "Tests/67-ProjectedTextureApp.h"

#include "Tests/MainSandbox.h"
#include "Tests/ShaderEnv.h"

#include "Tests/SpidexEngineApp.h"
#include "Games/GameApp.h"

using namespace Eugenix;

struct TestEntry 
{
	std::string key;
	std::string title;
	std::function<std::shared_ptr<SandboxApp>()> make;
};

static std::vector<TestEntry> EugenixTests;

#define REGISTER_TEST(KEY, TITLE, TYPE) \
    namespace { \
        struct TYPE##_AutoReg { \
            TYPE##_AutoReg() { \
                EugenixTests.push_back( \
                    TestEntry{ KEY, TITLE, []{ return std::make_shared<TYPE>(); } } \
                ); \
            } \
        } s_##TYPE##_AutoReg; \
    }

REGISTER_TEST("1", "TriangleApp", TriangleApp);
REGISTER_TEST("2", "SquareApp", SquareApp);
REGISTER_TEST("3", "SimpleCameraApp", SimpleCameraApp);
REGISTER_TEST("4", "TextureApp", TextureApp);
REGISTER_TEST("5", "TinyObjLoader", TinyObjLoaderApp);
REGISTER_TEST("6", "AssimpLoader", AssimpLoaderApp);
//REGISTER_TEST("7", "DebugDraw", DebugDrawerApp);
REGISTER_TEST("7", "SceneSystem", SceneSystemApp);
REGISTER_TEST("8", "Skybox", SkyboxApp);
REGISTER_TEST("9", "BinaryShadersSquad", BinadyShadersSuareApp);
REGISTER_TEST("10", "MainSandbox", MainSandbox);
REGISTER_TEST("11", "ShaderEnv", ShaderEnvTest);
REGISTER_TEST("12", "UBOTestApp", UBOTestApp);
REGISTER_TEST("13", "LearnOpenGLCurrent", LearnOpenGLCurrentApp);
REGISTER_TEST("14", "LearnOpenGLBlending", LearnOpenGLColorBlendingApp);
REGISTER_TEST("15", "LearnOpenGLCullFace", LearnOpenGLCullFaceApp);
REGISTER_TEST("16", "LearnOpenGLFramebuffers", LearnOpenGLFramebuffersApp);
REGISTER_TEST("17", "LearnOpenGLLighting", LearnOpenGLLightingApp);
REGISTER_TEST("18", "LearnOpenGLSkybox", LearnOpenGLSkyboxApp);
REGISTER_TEST("19", "LearnOpenGLStencil", LearnOpenGLStencilApp);
REGISTER_TEST("20", "LearnOpenGL - environment mapping", LearnOpenGLEnvironmentApp);
REGISTER_TEST("21", "LearnOpenGL - advanced data", LearnOpenGLAdvancedDataApp);
REGISTER_TEST("22", "LearnOpenGL - advanced GLSL", LearnOpenGLAdvancedGLSLApp);
REGISTER_TEST("23", "LearnOpenGL - geometry shader", LearnOpenGLGeometryShaderApp);
REGISTER_TEST("24", "LearnOpenGL - instancing", LearnOpenGLInstancingApp);
REGISTER_TEST("25", "LearnOpenGL - anti aliasing", LearnOpenGLAntiAliasingApp);
REGISTER_TEST("26", "LearnOpenGL - advanced lighting", LearnOpenGLAdvancedLightingApp);
REGISTER_TEST("27", "LearnOpenGL - gamma correction", LearnOpenGLGammaCorrectionApp);
REGISTER_TEST("28", "LearnOpenGL - shadow mapping", LearnOpenGLShadowMappingApp);
REGISTER_TEST("29", "LearnOpenGL - point shadows", LearnOpenGLPointShadowsApp);
REGISTER_TEST("33", "LearnOpenGL - normal mapping", LearnOpenGLNormalMappingApp);
REGISTER_TEST("34", "LearnOpenGL - parallax mapping", LearnOpenGLParallaxMappingApp);
REGISTER_TEST("35", "LearnOpenGL - PBR lighting", LearnOpenGLPBRLightingApp);
REGISTER_TEST("36", "LearnOpenGL - PBR image-based lighting", LearnOpenGLPBRIBLApp);
REGISTER_TEST("37", "LearnOpenGL - text rendering", LearnOpenGLTextRenderingApp);
REGISTER_TEST("38", "LearnOpenGL - Breakout", LearnOpenGLBreakoutApp);
REGISTER_TEST("39", "LearnOpenGL - weighted OIT", LearnOpenGLWeightedOITApp);
REGISTER_TEST("74", "LearnOpenGL - scene graph and frustum culling", LearnOpenGLSceneGraphApp);
REGISTER_TEST("75", "LearnOpenGL - CPU heightmap", LearnOpenGLHeightmapApp);
REGISTER_TEST("76", "LearnOpenGL - compute image", LearnOpenGLComputeImageApp);
REGISTER_TEST("77", "LearnOpenGL - physically based bloom", LearnOpenGLPhysBloomApp);
REGISTER_TEST("78", "LearnOpenGL - LTC area lights", LearnOpenGLAreaLightsApp);
REGISTER_TEST("79", "LearnOpenGL - skeletal animation", LearnOpenGLSkeletalAnimationApp);

REGISTER_TEST("30", "OGLDevAppBase", OGLDevAppBase);
REGISTER_TEST("31", "OGLDev skeletal animation", OGLDevSkeletalApp);
REGISTER_TEST("32", "OGLDev 39 - silhouette detection", OGLDevSilhouetteApp);
REGISTER_TEST("40", "OGLDev 30 - basic tessellation", OGLDevTessellationApp);
REGISTER_TEST("41", "OGLDev 31 - PN triangles", OGLDevPNTrianglesApp);
REGISTER_TEST("42", "OGLDev 33 - instanced rendering", OGLDevInstancingApp);
REGISTER_TEST("43", "OGLDev 35 - deferred G-buffer", OGLDevDeferred35App);
REGISTER_TEST("44", "OGLDev 36 - deferred lighting", OGLDevDeferred36App);
REGISTER_TEST("45", "OGLDev 37 - stencil light volumes", OGLDevDeferred37App);
REGISTER_TEST("46", "OGLDev 41 - object motion blur", OGLDevMotionBlur41App);
REGISTER_TEST("47", "OGLDev 42 - shadow PCF", OGLDevPCF42App);
REGISTER_TEST("48", "OGLDev 43 - point light shadows", OGLDevPointShadow43App);
REGISTER_TEST("49", "OGLDev 45 - screen space ambient occlusion", OGLDevSSAO45App);
REGISTER_TEST("53", "OGLDev 46 - SSAO depth reconstruction", OGLDevSSAO46App);
REGISTER_TEST("54", "OGLDev 47 - directional shadow mapping", OGLDevDirectionalShadow47App);
REGISTER_TEST("55", "OGLDev 48 - scene controls", OGLDevTweakUI48App);
REGISTER_TEST("56", "OGLDev 49 - cascaded shadow mapping", OGLDevCascadedShadow49App);
REGISTER_TEST("57", "OGLDev video 51 - quad tessellation", OGLDevQuadTessellation51App);
REGISTER_TEST("58", "OGLDev video 53 - vertex pulling", OGLDevVertexPulling53App);
REGISTER_TEST("59", "OGLDev video 54 - endless grid", OGLDevEndlessGrid54App);
REGISTER_TEST("60", "OGLDev video 55 - GLM camera", OGLDevGLMCamera55App);
REGISTER_TEST("61", "OGLDev video 56 - panorama to cubemap", OGLDevCubemap56App);
REGISTER_TEST("62", "OGLDev video 57 - compute particles", OGLDevComputeParticles57App);
REGISTER_TEST("63", "OGLDev video 58 - indirect rendering", OGLDevIndirectRendering58App);
REGISTER_TEST("64", "OGLDev video 59 - bindless textures", OGLDevBindlessTextures59App);
REGISTER_TEST("65", "OGLDev video 60 - Fresnel environment", OGLDevFresnel60App);
REGISTER_TEST("66", "OGLDev video 61 - compute cloth", OGLDevComputeCloth61App);
REGISTER_TEST("67", "OGLDev video 62 - SSAO", OGLDevSSAOVideo62App);
REGISTER_TEST("68", "OGLDev video 63 - HDR tone mapping", OGLDevHDR63App);
REGISTER_TEST("69", "OGLDev video 64 - PBR glTF", OGLDevPBR64App);
REGISTER_TEST("70", "OGLDev video 65 - clearcoat", OGLDevClearcoat65App);
REGISTER_TEST("72", "OGLDev video 66 - bloom", OGLDevBloom66App);
REGISTER_TEST("73", "OGLDev video 67 - projected textures", OGLDevProjectedTexture67App);

REGISTER_TEST("50", "TicTacToe", TicTacToeApp);
REGISTER_TEST("51", "Match2", Match2App);
REGISTER_TEST("52", "Isometric", IsometricApp);

REGISTER_TEST("71", "SpidexEngineApp", SpidexEngineApp);
REGISTER_TEST("85", "Game", GameApp);

static inline std::string trim(std::string s) 
{
	auto is_space = [](unsigned char c) { return std::isspace(c); };
	s.erase(s.begin(), std::find_if(s.begin(), s.end(), [&](unsigned char c) { return !is_space(c); }));
	s.erase(std::find_if(s.rbegin(), s.rend(), [&](unsigned char c) { return !is_space(c); }).base(), s.end());
	return s;
}

class TestRunner
{
public:
	static int Run(std::shared_ptr<SandboxApp> app)
	{
		return app->Run();
	}
};

int main()
{
    std::string lastKey;

    while (true) 
    {
        // Рисуем меню
        std::cout << "Select Test (q - exit";
        if (!lastKey.empty()) std::cout << ", Enter - rerun \"" << lastKey << "\"";
        std::cout << "):\n\n";

        for (const auto& t : EugenixTests)
        {
            std::cout << "  " << t.key << " - " << t.title << "\n";
        }
        std::cout << std::endl;

        std::string read;
        std::getline(std::cin, read);
        if (!std::cin.good()) break;

        read = trim(read);

        if (read == "q" || read == "Q") 
            break;

        if (read.empty()) 
        {
            if (lastKey.empty()) continue;
            read = lastKey;
        }

        const TestEntry* chosen = nullptr;

        auto it = std::find_if(EugenixTests.begin(), EugenixTests.end(), [&](const TestEntry& t) { return t.key == read; });
        if (it != EugenixTests.end())
        {
            chosen = &*it;
        }

        if (!chosen) 
        {
            std::cout << "Unknown test: \"" << read << "\"\n\n";
            continue;
        }

        lastKey = chosen->key;
        int result = 0;
        try 
        {
            result = TestRunner::Run(chosen->make());
        }
        catch (const std::exception& e) 
        {
            std::cout << "App threw exception: " << e.what() << "\n";
            result = -1;
        }
        catch (...) 
        {
            std::cout << "App threw unknown exception.\n";
            result = -2;
        }

        std::cout << "\nApp exit with code - " << result << "\n";
        std::cout << "===============================================================\n\n";
    }
}
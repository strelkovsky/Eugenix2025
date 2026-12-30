#pragma once

#include "GfxBenchmark/DynamicResolution.h"
#include "Tutorials/GltfScene.h"
#include "Tutorials/Terrain.h"
#include "Tutorials/BoatCamera.h"
#include "Tutorials/BoatRadar.h"
#include <optional>

namespace Eugenix::Vulkan::Tutorial
{
    struct GltfViewerOptions
    {
        using Resolution = Bistro::DynamicResolution;
        using SpecularAA = SceneRenderer::SpecularAA;
        using ProbeMode = SceneRenderer::ProbeMode;
        using SSRFilter = SceneRenderer::ScreenReflections::Filter;

        enum class LightPreset { Off, Points, Spots, Mixed };
        static constexpr const char* lightModes[] = {"off", "points", "spots", "mixed"};

        fs::path file, panorama, depthMap;
        std::optional<size_t> depthMaterial;
        std::optional<float> parallaxDepth, parallaxShadows;
        bool ibl{}, hideSky{}, probeRoom{}, ssr{}, ssrView{};
        bool physicalSky{}, night{}, hideSun{}, clouds{}, noCloudShadows{};
        bool linkPanels{};
        InstancedScene::Emission emission;
        float cloudCover = .48f, cloudDensity = .022f, cloudSpeed = 16.f;
        std::optional<float> sunElevation, sunAzimuth;
        std::optional<ProbeMode> probes;
        std::optional<LightPreset> localLights;
        std::optional<float> localIntensity, localShadows;
        SpecularAA specularAA = SpecularAA::Filtered;
        unsigned anisotropy = 4;
        std::optional<float> mipBias;
        SSRFilter ssrFilter = SSRFilter::None;
        bool cameraOnly{}, motionView{}, taa{}, taaWeights{};
        uint32_t tsrScale = 100;
        Resolution drs;
        bool traceResolution{};
        SceneRenderer::Exposure::Settings exposure;
        SceneRenderer::MotionBlur::Settings blur;
        SceneRenderer::RainDroplets::Settings droplets;
        std::optional<vec2> waterImpact;
        vec2 current{};
        Buoyancy::Settings buoyancy;
        BoatCamera::Settings boatCamera;
        int boatHud = BoatDashboard::Auto;
        bool instrumentsOnly{};
        BoatRadar::Settings radar;
        BoatTraffic::Settings traffic;

        bool autopilot{}, navigationDebug{};
        bool avoidance = true;
        float pilotSpeed = BoatAutopilot::defaultSpeed;
        float ripples = 1.f, splashes = 1.f;
        float trail = 1.f, bow = 1.f, foam = 1.f;
        float wash = 1.f, engineSpray = 1.f;
        SceneRenderer::Bloom::Settings bloom;
        Bistro::DepthOfField dof = SceneRenderer::DepthOfField::defaults;
        Bistro::ColorGrading grade{.enabled = false};
        bool traceExposure{};
        bool volumetrics{};
        SceneRenderer::VolumetricLighting volume;
        bool contacts{}, contactView{};
        std::optional<float> contactLength, contactThickness, contactStrength;
        bool gtao{}, gtaoSpatial{}, gtaoView{};
        bool rain{}, wet{}, openRoof{}, foliage{}, wind{};
        std::optional<GrassPatch> grass;
        std::optional<Terrain> terrain;
        int windMaterial = -1, foliageMaterial = -1;
        SceneRenderer::LeafLighting leaves;
        float windStrength = 1.f, windSpeed = 1.f, windAzimuth = -20.f;
        std::optional<float> wetness, rainfall;
        bool ssgi{}, ssgiSpatial{}, ssgiView{};
        std::optional<float> gtaoRadius, gtaoStrength, gtaoHistory;
        std::optional<float> ssgiRadius, ssgiStrength, ssgiHistory;
        bool taaStability = true;
        float taaSharpness = .65f;
        std::optional<float> taaAntiGhosting, taaHistory;
        float intensity = 1.f, yaw{};
        std::optional<float> lodPixels, shadowTexels, pcssRadius;
        static constexpr float defaultRadius = .5f;
        bool smoothLod{}, shadowCache{}, shadowSplit{}, csm{}, csmView{};
        bool grid{}, spin{}, noInstancing{}, cpuCulling{}, noBindless{}, hiZ{}, temporalHiZ{};

        void enableTraffic()
        {
            enableWater();
            traffic.enabled = true;
            buoyancy.enabled = buoyancy.steering = buoyancy.collisions = true;
        }

        Grove& enableGrove()
        {
            if (!terrain)
                terrain.emplace();
            if (!terrain->grove)
                terrain->grove.emplace();
            return *terrain->grove;
        }

        vec4& enableWater()
        {
            enableForest(true);
            auto& water = terrain->shading.water;
            if (water.y == 0.f)
                water.y = .12f;
            return water;
        }

        void enableForest(bool biomes, bool map = false)
        {
            auto& grove = enableGrove();
            if (grove.impostorPixels == 0.f)
                grove.impostorPixels = 128.f;
            if (!terrain->horizon)
                terrain->shading.distanceFog = .06f;
            terrain->forest = terrain->horizon = terrain->streaming = true;
            if (biomes)
            {
                auto& mode = terrain->shading.climate.w;
                mode = std::max(mode, map ? 2.f : 1.f);
            }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial

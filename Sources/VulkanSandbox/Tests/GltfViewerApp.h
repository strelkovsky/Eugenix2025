#pragma once

#include "GfxBenchmark/DynamicResolution.h"
#include "Tutorials/GltfScene.h"
#include "Tutorials/Terrain.h"
#include "Tutorials/BoatCamera.h"
#include "Tutorials/BoatRadar.h"
#include "Tutorials/BoatNavigationDebug.h"
#include <glm/gtc/packing.hpp>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace Eugenix::Vulkan::Tutorial
{
    class GltfViewerApp final : public RasterLesson
    {
      public:
        using Resolution = Bistro::DynamicResolution;
        using SpecularAA = SceneRenderer::SpecularAA;
        static constexpr const char* specularModes[] = {"off", "classic", "filtered"};
        using ProbeMode = SceneRenderer::ProbeMode;
        using VolumeView = SceneRenderer::VolumetricLighting::View;
        using SSRFilter = SceneRenderer::ScreenReflections::Filter;

        enum class LightPreset { Off, Points, Spots, Mixed };
        static constexpr const char* lightModes[] = {"off", "points", "spots", "mixed"};

        struct Options
        {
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

        GltfViewerApp(const char* title, int frames) : GltfViewerApp(title, frames, Options{}) {}

        GltfViewerApp(const char* title, int frames, const Options& options)
            : RasterLesson(title, frames), _grid(options.grid), _spin(options.spin),
              _cpuCulling(options.cpuCulling), _noBindless(options.noBindless),
              _requestHiZ(options.hiZ || options.temporalHiZ), _requestTemporal(options.temporalHiZ),
              _lod(options.lodPixels.value_or(0.f) > 0), _requestSmooth(options.smoothLod),
              _shadowLod(options.shadowTexels.value_or(0.f) > 0), _requestCache(options.shadowCache),
              _requestSplit(options.shadowSplit), _csm(options.csm), _csmView(options.csmView),
              _pcss(options.pcssRadius.has_value()), _pcssRadius(options.pcssRadius.value_or(Options::defaultRadius)),
              _lodPixels(_lod ? *options.lodPixels : 1.f),
              _shadowTexels(_shadowLod ? *options.shadowTexels : 1.f),
              _file(options.file.empty() && !options.terrain ? fs::path(TUTORIAL_ASSETS) / "Tutorial64/DamagedHelmet/DamagedHelmet.gltf"
                                         : options.file)
        {
            _depthMap = options.depthMap;
            _depthMaterial = options.depthMaterial.value_or(0);
            _tiled = options.parallaxDepth.has_value() && _depthMap.empty();
            _openRoof = options.openRoof;
            _foliageMaterial = options.foliageMaterial;
            _renderer.leaves = options.leaves;
            const int windMaterial = options.windMaterial >= 0 ? options.windMaterial : _foliageMaterial;
            _grass = options.grass;
            _terrain = options.terrain;
            if (_terrain && _terrain->shading.climate.w > 0.f)
                _terrain->shading.climate.x = float(_terrain->streamSeed);
            const bool grove = _terrain && _terrain->grove;
            if (_terrain && _terrain->forest)
            {
                _terrain->forest = grove && _terrain->grove->trees.limit != 0;
                _requestSmooth |= _terrain->forest;
            }
            if ((grove || (_terrain && _terrain->streaming)) && !options.lodPixels)
            {
                _lod = true;
                _lodPixels = 3.f;
            }
            if (_terrain && !grove && !_grass && options.wind && windMaterial < 0 && !options.foliage)
                _grass.emplace();
            _plants = options.foliage || (!grove && options.wind && windMaterial < 0 && !_grass);
            _room = options.probeRoom || _tiled || options.linkPanels || (!_terrain && (_openRoof || _plants || _grass));
            _initialWind = {windMaterial, options.wind ? options.windStrength : 0.f, options.windAzimuth};
            _windSpeed = options.windSpeed;
            auto& weather = _renderer.weather;
            weather.rain = options.rainfall.value_or(options.rain ? 1.f : 0.f);
            weather.wetness = options.wetness.value_or(options.wet || weather.rain > 0.f ? 1.f : 0.f);
            _linkPanels = options.linkPanels;
            _initialEmission = options.emission;
            const bool local = options.localIntensity.has_value() || options.localShadows.has_value();
            _lightPreset = options.localLights.value_or(local ? LightPreset::Mixed :
                                                       _linkPanels ? LightPreset::Points : LightPreset::Off);
            _shadowStrength = options.localShadows.value_or(1.f);
            _lightIntensity = options.localIntensity.value_or(1.f);
            _renderer.parallaxDepth = options.parallaxDepth.value_or(_depthMap.empty() ? 0.f : .025f);
            _renderer.parallaxShadows = options.parallaxShadows.value_or(1.f);
            _renderer.specularAA = options.specularAA;
            _renderer.mipBias = options.mipBias;
            _requestedAF = options.anisotropy;
            _config.vulkan.optionalSamplerAnisotropy = true;
            _meter.settings = options.exposure;
            _blur.settings = options.blur;
            _droplets.settings = options.droplets;
            _initialInteraction.scripted = options.waterImpact;
            _initialInteraction.current = options.current;
            _buoyancy.settings = options.buoyancy;
            _boatCamera.settings = options.boatCamera;
            _dashboard.mode = options.boatHud;
            _radar.settings = options.radar;
            _traffic.settings = options.traffic;
            _navigationDebug.enabled = options.navigationDebug;
            _pilot.cruise = options.pilotSpeed;
            _avoid.enabled = options.avoidance;
            if (options.autopilot)
                togglePilot();
            _dashboard.hideViewer = options.instrumentsOnly;
            if (options.instrumentsOnly)
                _config.debug.showRenderStats = false;
            _initialInteraction.ripples = options.ripples;
            _initialInteraction.splashes = options.splashes;
            _initialInteraction.trail = options.trail;
            _initialInteraction.bow = options.bow;
            _initialInteraction.foam = options.foam;
            _initialInteraction.engine.strength = options.wash;
            _initialInteraction.engine.spray = options.engineSpray;
            _bloom.settings = options.bloom;
            _dof.settings = options.dof;
            _grade = options.grade;
            _traceExposure = options.traceExposure;
            _volumetrics = options.volumetrics;
            _volume = options.volume;
            _contacts = options.contacts;
            _contact.show = options.contactView;
            _contact.length = options.contactLength.value_or(_contact.length);
            _contact.thickness = options.contactThickness.value_or(_contact.thickness);
            _contact.strength = options.contactStrength.value_or(_contact.strength);
            _gtao = options.gtao;
            _ao.temporal = !options.gtaoSpatial;
            _ao.show = options.gtaoView;
            _ao.radius = options.gtaoRadius.value_or(_ao.radius);
            _ao.strength = options.gtaoStrength.value_or(_ao.strength);
            _ao.historyWeight = options.gtaoHistory.value_or(_ao.historyWeight);
            _ssgi = options.ssgi;
            _gi.temporal = !options.ssgiSpatial;
            _gi.show = options.ssgiView;
            _gi.radius = options.ssgiRadius.value_or(_gi.radius);
            _gi.strength = options.ssgiStrength.value_or(_gi.strength);
            _gi.historyWeight = options.ssgiHistory.value_or(_gi.historyWeight);
            _taa = options.taa;
            _tsrScale = options.tsrScale;
            _drs = options.drs;
            _traceResolution = options.traceResolution;
            _taaWeights = options.taaWeights;
            _antialiasing.stability = options.taaStability;
            _taaSharpness = options.taaSharpness;
            if (options.taaAntiGhosting)
                _antialiasing.antiGhosting = *options.taaAntiGhosting;
            if (options.taaHistory)
                _antialiasing.historyWeight = *options.taaHistory;
            _ssr = options.ssr || options.ssrView || options.ssrFilter != SSRFilter::None;
            _reflections.filter = options.ssrFilter;
            _reflections.showConfidence = options.ssrView;
            _reflections.motionVectors = !options.cameraOnly;
            _reflections.showMotion = options.motionView;
            _environment.physicalSky = options.physicalSky || options.night || (_terrain && options.panorama.empty());
            _ibl = options.ibl || _room || options.probes.has_value() || _ssr || _environment.physicalSky;
            _environment.night = options.night;
            _showSun = !options.hideSun;
            _environment.clouds.enabled = options.clouds;
            _environment.clouds.shadows = !options.noCloudShadows;
            _environment.clouds.coverage = options.cloudCover;
            _environment.clouds.density = options.cloudDensity;
            _cloudSpeed = options.cloudSpeed;
            _azimuth = options.sunAzimuth.value_or(_azimuth);
            if (options.sunElevation)
                _elevation = std::tan(radians(*options.sunElevation));
            _environment.mode = options.probes.value_or(_room ? ProbeMode::Corrected : ProbeMode::Global);
            _showSky = !options.hideSky;
            _panorama = options.panorama;
            _environment.intensity = options.intensity;
            _yaw = options.yaw;
            if (options.noInstancing)
                disableInstancing();
            _config.window = {title, 1440, 900};
            _config.vulkan.demoteToHelper = true;
            _config.vulkan.optionalMultiDrawIndirect = true;
            _config.vulkan.optionalIndirectFirstInstance = true;
            _config.vulkan.descriptorIndexing = true;
            _reload.bistro = true;
            localShadowBinding = true;
            maxDraws = 4096;
            uniformBytesPerDraw = sizeof(SceneRenderer::Params);
        }

      private:
        Result<Texture*> loadPanorama(const fs::path& file)
        {
            const auto name = file.string();
            int w{}, h{}, channels{};
            if (!stbi_is_hdr(name.c_str()) || !stbi_info(name.c_str(), &w, &h, &channels) ||
                h <= 0 || h > 4096 || w != 2 * h)
                return fail(ErrorKind::Asset, "Expected a 2:1 Radiance HDR panorama up to 8192x4096: " + name);

            std::unique_ptr<float[], decltype(&stbi_image_free)> rgb(
                stbi_loadf(name.c_str(), &w, &h, &channels, STBI_rgb), stbi_image_free);
            if (!rgb)
                return fail(ErrorKind::Asset, "Cannot decode HDR panorama: " + name);

            // Preserve linear radiance above one. Alpha is coverage in the shared probe filter.
            std::vector<uvec2> texels(size_t(w) * h);
            for (size_t i = 0; i < texels.size(); ++i)
            {
                const vec3 c = min(make_vec3(rgb.get() + 3 * i), vec3(65504.f));
                texels[i] = {packHalf2x16(vec2(c)), packHalf2x16(vec2(c.z, 1.f))};
            }
            return pixels(w, h, hdr, texels.data(), texels.size() * sizeof(uvec2), true);
        }

        Result<> prepareSample() override
        {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(_physicalDevice, &props);
            const float limit = _config.vulkan.enableSamplerAnisotropy ? props.limits.maxSamplerAnisotropy : 1.f;
            EX_TRY(textureTable.prepareFilters(_device, repeatSampler, sampler, limit));
            textureTable.level = std::min(uint32_t(std::bit_width(_requestedAF) - 1), uint32_t(textureTable.filters.size() - 1));
            materialAnisotropy = float(1u << textureTable.level);

            _canGrade = SceneRenderer::supportsGrading(*this);
            if (_grade.enabled && !_canGrade)
                return fail(ErrorKind::Unsupported, "Color grading requires compute and a filterable RGBA16F storage volume");
            _canMeter = SceneRenderer::graphicsCompute(*this);
            if (_meter.settings.automatic && !_canMeter)
                return fail(ErrorKind::Unsupported, "Auto exposure requires compute on the graphics queue");
            _canIBL = SceneRenderer::supportsIBL(*this);
            _canSSR = _canIBL && SceneRenderer::supportsDepthPyramid(*this);
            _canMotion = _canSSR && SceneRenderer::supportsMotion(*this);
            _attachmentLimit = SceneRenderer::attachmentLimit(*this);
            if (_taa && _ssr && !_canMotion && !maskView())
                return fail(ErrorKind::Unsupported, "TAA with SSR requires five color attachments");
            if (_reflections.showMotion && !_canMotion)
                return fail(ErrorKind::Unsupported, "Motion view requires SSR and five color attachments");
            _reflections.motionVectors &= _canMotion;
            if (_ssr && !_canSSR)
                return fail(ErrorKind::Unsupported, "SSR requires IBL and an R32F depth pyramid");
            if (_ibl && !_canIBL)
                return fail(ErrorKind::Unsupported, "IBL requires graphics queue compute and filterable RGBA16F storage");
            if (!_panorama.empty())
            {
                EX_ASSIGN(_environment.panorama, loadPanorama(_panorama));
                _environment.panorama->panorama = true;
            }

            if (_terrain && _terrain->streaming && (_grid || (_spin && _file.empty())))
                return fail(ErrorKind::InvalidState, "Terrain streaming requires a fixed world without grid copies");
            if (_terrain && _room)
                return fail(ErrorKind::InvalidState, "Terrain cannot be combined with the gallery or its tiled floor");
            std::expected<Assets::Gltf::Scene, std::string> scene;
            if (!_file.empty())
                scene = Assets::Gltf::Load(_file);
            if (!scene)
                return fail(ErrorKind::Asset, _file.string() + ": " + scene.error());

            std::optional<SceneRenderer::Relief> relief;
            if (!_depthMap.empty())
            {
                EX_ASSIGN(relief, loadRelief(*scene, _depthMaterial, _depthMap));
            }

            const auto importedObjects = scene->instances.size();
            // Fit only in the viewer. The importer keeps original units, node transforms and pivots.
            std::optional<Geometry::MeshBounds> bounds;
            for (const auto& instance : scene->instances)
            {
                const auto& matrix = scene->nodes[instance.node].world;
                const auto part = Geometry::ComputeBounds(scene->meshes[instance.mesh].vertices,
                    [&](const Geometry::Vertex& v) { return vec3(matrix * vec4(v.position, 1.f)); });
                if (!part)
                    return fail(ErrorKind::Asset, "Invalid transformed glTF geometry");
                bounds = bounds ? Geometry::MergeBounds(*bounds, *part) : part;
                if (!bounds)
                    return fail(ErrorKind::Asset, "Invalid glTF scene bounds");
            }
            mat4 root(1.f);
            if (!_file.empty())
            {
                if (!bounds || !(length(bounds->box.extents) > 0.f))
                    return fail(ErrorKind::Asset, "Empty glTF scene bounds");
                const auto fit = 2.f / length(bounds->box.extents);
                root = translate(scale(mat4(1), vec3(fit)), -bounds->box.center);
                _extents = bounds->box.extents * fit;
            }
            if (_foliageMaterial >= 0 && size_t(_foliageMaterial) >= scene->materials.size())
                return fail(ErrorKind::Asset, "Invalid glTF foliage material index");
            if (_initialWind.material >= 0 && size_t(_initialWind.material) >= scene->materials.size())
                return fail(ErrorKind::Asset, "Invalid glTF wind material index");
            if (_room)
            {
                EX_ASSIGN(_panels, addProbeRoom(*scene, root, _extents.y, _tiled, _openRoof, _plants,
                                                _grass ? &*_grass : nullptr));
                if (_tiled)
                {
                    _depthMaterial = _panels.floor;
                    relief = tiledFloor(_panels.floor);
                }
                root = mat4(1.f);
                _extents = {1.55f, 1.05f, 1.1f};
                _environment.probes = {{
                    {{-.61f, .05f, .52f}, {-1.5f, -.96f, -1.05f}, {.42f, 1.f, 1.2f}, .48f},
                    {{ .61f, .05f, .52f}, {-.42f, -.96f, -1.05f}, {1.5f, 1.f, 1.2f}, .48f}
                }};
            }
            else if (_terrain)
            {
                EX_TRY(_terrain->populate(*scene, root, _extents.y, _grass ? &*_grass : nullptr, _plants, _panels));
                root = mat4(1.f);
                _extents = {HeightField::extent, 1.5f, HeightField::extent};
                std::printf("glTF terrain | %s | %ux%u | triangles %zu | height %.3f | slope %.1f\n",
                            _terrain->file.empty() ? "hills" : "heightmap", HeightField::cells + 1,
                            HeightField::cells + 1, size_t(HeightField::finePlanes), _terrain->height,
                            _grass ? _grass->maxSlope : 0.f);
            }
            if (_panels.foliage && _initialWind.material < 0)
                _initialWind.material = int(*_panels.foliage);
            if (_grass && _initialWind.material < 0)
                _initialWind.material = int(_grass->material);
            if (_terrain && _terrain->grove)
            {
                const auto& grove = *_terrain->grove;
                for (auto* species : {&grove.trees, &grove.bushes})
                    if (species->limit && _initialWind.material < 0)
                        _initialWind.material = int(species->material);
                if (!_terrain->streaming)
                    std::printf("glTF grove | trees %u/%u | bushes %u/%u | seed %u\n",
                                grove.trees.planted, grove.trees.limit, grove.bushes.planted, grove.bushes.limit, grove.seed);
            }
            // The UI can inspect the selected slot before the first scene update.
            if (_initialEmission.material >= 0 && size_t(_initialEmission.material) >= scene->materials.size())
                return fail(ErrorKind::Asset, "Invalid glTF emissive material index");
            _camera = initialCamera();

            std::optional<SceneRenderer::Ground> ground;
            if (_terrain)
                ground = _terrain->surface();
            EX_TRY(_renderer.uploadGltf(*this, _scene, *scene, root, relief ? &*relief : nullptr,
                                        _grass ? &*_grass : nullptr, ground ? &*ground : nullptr));
            if (_terrain)
            {
                std::vector<uint8_t>().swap(_terrain->detail.pixels);
                // Transfer painted coverage to the worker before discarding CPU textures.
                if (_terrain->streaming)
                    EX_TRY(prepareWindow(*scene));
                else
                    std::vector<uint8_t>().swap(_terrain->splat.pixels);
                _scene.showGroundLod = _terrain->showLod;
                _scene.groundShading = _terrain->shading;
                if (_scene.groundShading.water.y > 0.f)
                {
                    _scene.interaction = _initialInteraction;
                    _scene.interaction.objects.resize(importedObjects);
                }
                const auto& shading = _scene.groundShading;
                if (shading.water.y > 0.f)
                    std::printf("glTF water lighting | caustics %.2f | scattering %.2f\n",
                                shading.waterLight.x, shading.waterLight.y);
                if (shading.water.y > 0.f)
                {
                    std::printf("glTF underwater | IOR %.3f | view %d\n", shading.underwaterIOR, shading.underwaterView);
                    std::printf("glTF waterline | radius %.3f\n", shading.waterlineRadius);
                    std::printf("glTF underwater shafts | strength %.2f\n", shading.waterShafts);
                    std::printf("glTF water particles | density %.2f | speed %.2f\n", shading.particleDensity, shading.particleSpeed);
                }
                const auto climate = shading.climate;
                if (climate.w > 0.f)
                    std::printf("glTF biomes | seed %.0f | moisture %.3f | scale %.3f | map %d\n",
                                climate.x, climate.y, climate.z, int(climate.w == 2.f));
                std::printf("glTF terrain material | %s | tiles %.2f | sharpness %.1f | strength %.2f\n",
                            shading.names[shading.mode], shading.frequency, shading.sharpness, shading.strength);
                std::printf("glTF terrain maps | splat %dx%d | detail %dx%d | strength %.2f\n",
                            _terrain->splat.width, _terrain->splat.height, _terrain->detail.width, _terrain->detail.height,
                            shading.detailStrength);
            }
            _scene.emission = _initialEmission;
            if (_foliageMaterial >= 0)
                EX_TRY(_scene.markFoliage(size_t(_foliageMaterial)));
            const auto setLeaves = [&](size_t index, const Imaging::ImageData& leaf) -> Result<>
            {
                EX_TRY(_scene.markFoliage(index));
                auto& material = _scene.materials[index];
                if (_scene.groundShading.climate.w > 0.f)
                    material.factors.flags.y |= 64u;
                if (material.factors.emissionCutoff.w < 0.f)
                    material.factors.flags.y |= 4u; // Opaque leaves store thickness. Cutouts use alpha for coverage.
                EX_ASSIGN(material.albedo, pixels(leaf.width, leaf.height, VK_FORMAT_R8G8B8A8_SRGB,
                                                  leaf.pixels.data(), leaf.pixels.size(), true));
                material.albedo->repeat = false;
                return {};
            };
            if (_panels.foliage)
                EX_TRY(setLeaves(*_panels.foliage, leafAlbedo()));
            if (_grass)
                EX_TRY(setLeaves(_grass->material, GrassPatch::albedo()));
            if (_terrain && _terrain->grove)
            {
                const auto& grove = *_terrain->grove;
                _scene.impostorPixels = grove.impostorPixels;
                const auto loadPlant = [&](const Grove::Species& species, bool tree) -> Result<>
                {
                    if (!species.limit)
                        return {};
                    const auto leaves = Grove::atlas(tree);
                    EX_TRY(setLeaves(species.material, leaves));
                    if (!grove.impostorPixels)
                        return {};

                    auto& range = _scene.ranges[species.mesh];
                    GroveImpostor atlas;
                    atlas.bake(scene->meshes[species.mesh], range.bounds, leaves);
                    auto material = _scene.materials[species.material];
                    const auto& color = atlas.albedo;
                    const auto& normal = atlas.normals;
                    EX_ASSIGN(material.albedo, pixels(color.width, color.height, VK_FORMAT_R8G8B8A8_SRGB,
                                                      color.pixels.data(), color.pixels.size(), true));
                    EX_ASSIGN(material.normal, pixels(normal.width, normal.height, VK_FORMAT_R8G8B8A8_UNORM,
                                                      normal.pixels.data(), normal.pixels.size(), true));
                    material.albedo->repeat = material.normal->repeat = false;
                    material.factors.flags.y |= 1u;
                    material.factors.flags.w = uint32_t(_scene.materials.size());
                    range.impostorMaterial = uint32_t(_scene.materials.size());
                    _scene.materials.push_back(material);
                    return {};
                };
                EX_TRY(loadPlant(grove.trees, true));
                EX_TRY(loadPlant(grove.bushes, false));
                if (_terrain->forest)
                {
                    _scene.forestTree = grove.trees.material + 1;
                    const auto atlas = _scene.ranges[grove.trees.mesh].impostorMaterial;
                    for (auto& object : _scene.objects)
                        if (_scene.ranges[object.mesh].forest)
                            object.material = atlas;
                }
            }
            if (_grass || _panels.foliage || _foliageMaterial >= 0 || (_terrain && _terrain->grove))
                std::printf("glTF foliage | imported %d | gallery %d | transmission %.3f | thickness %.3f\n",
                            _foliageMaterial, int(_panels.foliage.has_value()), _renderer.leaves.transmission,
                            _renderer.leaves.thickness);
            _scene.wind = _initialWind;
            if (_initialWind.material >= 0)
                std::printf("glTF wind | material %d | strength %.3f | speed %.3f | azimuth %.1f\n",
                            _initialWind.material, _initialWind.strength, _windSpeed, _initialWind.azimuth);
            applyLightPreset(_lightPreset);
            _scene.lightIntensity = _lightIntensity;
            _scene.localShadowStrength = _shadowStrength;
            EX_TRY(_renderer.configureIndirect(*this, _scene));
            if (_noBindless)
                _scene.bindless = false;
            _scene.transitions.enabled = _requestSmooth;
            _scene.cacheShadows = _requestCache;
            _scene.splitShadows = _requestSplit;
            _scene.temporalHiZ = _requestTemporal;
            _scene.hiZ = _requestHiZ && _scene.supportsHiZ();
            if (_cpuCulling)
                _scene.gpuCulling = false;
            EX_ASSIGN(_shadow, texture({2048, 2048}, VK_FORMAT_D32_SFLOAT));

            _treeSize = _scene.graph.size();
            _objectCount = _scene.objects.size();
            for (size_t i = 0; i < _treeSize; ++i)
                _edits.push_back({_scene.graph[i].local});
            if (_room || (_terrain && !_file.empty()))
            {
                _selected = 1; // Imported subject, independent of the static environment.
                _edits[_selected].dynamicCaster = true;
                _scene.setDynamicCaster(_selected, true);
            }
            EX_TRY(layoutGrid());
            _images = scene->images.size();
            std::printf("glTF scene | %zu nodes | %zu meshes | %zu instances | %zu materials | %zu images\n",
                        scene->nodes.size(), _scene.ranges.size(), _scene.objects.size(), _scene.materials.size(), _images);
            std::printf("glTF geometry | %u vertices | %u indices | %u extra LOD indices\n",
                        _scene.vertexCount, _scene.indexCount - _scene.lodIndexCount, _scene.lodIndexCount);
            return {};
        }

#include "GltfResolution.inl"
#include "Tutorials/TerrainWindow.inl"

        void releaseSample() override
        {
            if (_scene.waterQueries)
            {
                if (_buoyancy.settings.enabled)
                    std::printf("glTF buoyancy | bodies %zu | afloat %u | grounded %u | peak heave %.6f | tilt %.4f deg\n",
                                _buoyancy.bodies.size(), _buoyancy.afloat, _buoyancy.grounded,
                                _buoyancy.peakHeave, _buoyancy.peakTilt);
                const auto& hits = _scene.interaction;
                if (hits.current != vec2(0.f) || _buoyancy.settings.enabled)
                {
                    const auto* first = _buoyancy.bodies.empty() ? nullptr : &_buoyancy.bodies.front();
                    const auto offset = first ? first->offset : vec2(0.f);
                    const auto speed = first ? first->speed : vec2(0.f);
                    std::printf("glTF current | flow %.4f %.4f | bank %u | blocked frames %u | first drift %.6f %.6f | speed %.6f %.6f\n",
                                hits.current.x, hits.current.y, _buoyancy.atBank, _buoyancy.bankContacts,
                                offset.x, offset.y, speed.x, speed.y);
                }
                if (_dashboard.enabled(_buoyancy.settings))
                    _dashboard.report();
                _radar.report();
                _radar.navigation.reportChannel(_buoyancy.settings.boat);
                if (_traffic.settings.network.steers())
                    _pilot.reportTurns(_buoyancy.settings.boat);
                _traffic.report(_buoyancy);
                _navigationDebug.report();
                if (_pilot.boat >= 0)
                    _avoid.rules.report(size_t(_pilot.boat));
                if (_avoid.enabled && _pilot.mode != BoatAutopilot::Off)
                    std::printf("glTF avoidance | maneuvers %d | traffic %d | shoals %d | stops %d\n",
                                _avoid.maneuvers, _avoid.traffic, _avoid.shoals, _avoid.stops);
                if (_pilot.mode != BoatAutopilot::Off)
                    std::printf("glTF autopilot | %s | cruise %.4f | throttle %.5f | rudder %.5f\n",
                                pilotStatus(), _pilot.cruise, _buoyancy.throttle(), _buoyancy.rudder());
                if (_buoyancy.settings.steering || hits.engine.emitted)
                {
                    const auto& engine = hits.engine;
                    const auto head = engine.count ? engine.packets[0] : PropellerWash::Packet{};
                    std::printf("glTF engine | emitted %u | active %u | load %.6f | jet %.6f %.6f | turn %.6f\n",
                                engine.emitted, engine.count, head.source.w, head.jet.x, head.jet.y, head.jet.w);
                }
                if (_boatCamera.settings.mode != BoatCamera::Free)
                {
                    const auto eye = _camera.getCameraPosition();
                    const auto& view = _camera.Pose();
                    std::printf("glTF boat camera | mode %d | avoided %u | arm %.6f | lift %.6f | eye %.6f %.6f %.6f | angles %.6f %.6f\n",
                                _boatCamera.active, _boatCamera.avoided, _boatCamera.arm, _boatCamera.lift,
                                eye.x, eye.y, eye.z, view.Yaw(), view.Pitch());
                }
                const auto& helm = _buoyancy.settings;
                if (helm.enabled && helm.collisions)
                {
                    std::printf("glTF collisions | impacts %u | splashes %u | peak closing %.6f\n",
                                _buoyancy.impacts, hits.collisionSplashes, _buoyancy.peakClosing);
                    if (_buoyancy.bodies.size() >= 2)
                    {
                        const auto& second = _buoyancy.bodies[1];
                        const auto contact = Hulls::intersect(_buoyancy.bodies[0].footprint(), second.footprint());
                        std::printf("glTF second hull | drift %.6f %.6f | speed %.6f %.6f | turn %.6f | overlap %.6f\n",
                                    second.offset.x, second.offset.y, second.speed.x, second.speed.y,
                                    glm::degrees(second.heading), contact ? contact->depth : 0.f);
                    }
                }
                if (helm.enabled && helm.steering && size_t(helm.boat) < _buoyancy.bodies.size())
                {
                    const auto& boat = _buoyancy.bodies[helm.boat];
                    if (_radar.settings.dock)
                    {
                        const auto pose = boat.footprint();
                        const float heading = BoatDashboard::bearing(-Hulls::perpendicular(pose.right));
                        const float target = _radar.settings.dockHeading;
                        std::printf("glTF docking | target %.3f | heading %.3f | error %.3f | offset %.5f | "
                                    "speed %.5f | moored %d\n", target, heading,
                                    std::remainder(target - heading, 360.f), _radar.dockDistance(pose.center),
                                    length(boat.speed), int(_buoyancy.moored));
                    }
                    std::printf("glTF helm | boat %d | turn %.6f deg | yaw %.6f deg/s | through water %.6f\n",
                                helm.boat + 1, glm::degrees(boat.heading), glm::degrees(boat.yawRate),
                                length(boat.speed - hits.current));
                }
                std::printf("glTF water impacts | placed %u | crossings %u | wake %u | rejected %u | active %u\n",
                            hits.clicks, hits.crossings, hits.strokes, hits.rejected, hits.count);
                std::printf("glTF boat wakes | active %u | samples %u\n", hits.activeWakes, hits.wakeSamples);
                const auto& t = _scene.waterTargets;
                std::printf("glTF reflection updates | captures %u | reused %u | outside %u | occluded %u | reprojected %u\n",
                            t.captures, t.reused, t.outside, t.occluded, t.reprojections);
                std::printf("glTF underwater captures | bottom %u | reused %u | shore %u | reused %u\n",
                            t.bottomCaptures, t.bottomReused, t.shore.captures, t.shore.reused);
                const auto& pacing = t.pacing;
                std::printf("glTF water pacing | both %u | bottom %u | shore %u | neither %u | advanced %u\n",
                            pacing.both, pacing.bottomOnly, pacing.shoreOnly, pacing.neither, pacing.advanced);
                std::printf("glTF water resolution | bottom half %u quarter %u | shore half %u quarter %u | pixels %llu\n",
                            t.bottomCaptures - t.reducedCaptures, t.reducedCaptures,
                            t.shore.captures - t.shore.reducedCaptures, t.shore.reducedCaptures,
                            static_cast<unsigned long long>(t.capturedPixels + t.shore.capturedPixels));
                vkDestroyQueryPool(_device, _scene.waterQueries, nullptr);
                _scene.waterQueries = VK_NULL_HANDLE;
            }
        }

        Result<> resizeSample() override
        {
            resetResolution();
            _meter.reset();
            if (cameraScaled())
                std::printf("glTF TSR | %u%% | raster %ux%u | display %ux%u\n", _tsrScale,
                            color->extent.width, color->extent.height, extent.width, extent.height);
            _scene.resetOcclusionTargets();
            _scene.waterTargets = {};
            _reflections.targets = {};
            _antialiasing.targets = {};
            _ao.targets = {};
            _gi.targets = {};
            _contact.targets = {};
            _volume.targets = {};
            _blur.targets = {};
            _droplets.resolved = nullptr;
            _bloom.targets = {};
            _dof.targets = {};
            _environment.clouds.layer = nullptr;
            _atlas = nullptr;
            return {};
        }

        void shadersReloaded(const std::set<std::string>& changed, const PipelineStats&) override
        {
            _meter.reset();
            _scene.waterTargets.invalidate();
            if (changed.contains("BistroGrade.comp"))
                _grade.dirty = true;
            if (changed.contains("BistroEnvironment.comp") || changed.contains("BistroPanorama.comp") ||
                changed.contains("BistroGltfSky.comp") || changed.contains("BistroSkyView.frag") ||
                changed.contains("BistroIBL.comp") || changed.contains("BistroBRDF.comp"))
                _environment.ready = false;
            if (changed.contains("BistroCloudNoise.frag"))
                _environment.clouds.noiseReady = false;
            if (changed.contains("BistroBRDF.comp"))
                _environment.brdfReady = false;
            if (changed.contains("BistroCloudShadow.frag"))
                _environment.clouds.cachedShadow.reset();
            _environment.invalidateProbes();
            _reflections.resetHistory();
            _antialiasing.resetHistory();
            _ao.resetHistory();
            _gi.resetHistory();
            _blur.resetHistory();
            _scene.invalidateShadowMap();
        }

        void onFrameComplete(RenderStats& frame, std::span<const double>) override
        {
            if (_drs.enabled)
                completeResolution(frame);
            _meter.complete(_frameIndex, _traceExposure);
        }

        void sampleResources(ResourceCatalog& list) override
        {
            const auto& motion = _blur.targets;
            if (motion.source)
                list.add("glTF shutter velocity", motion.source);
            if (motion.resolved)
            {
                list.add("glTF velocity TileMax", motion.tiles);
                list.add("glTF velocity NeighborMax", motion.neighbors);
                list.add("glTF motion blur", motion.resolved);
            }
            const auto& focus = _dof.targets;
            if (focus.resolved)
            {
                list.add("glTF focus depth", focus.camera);
                list.add("glTF focus resolve", focus.resolved);
                if (focus.packed)
                {
                    list.add("glTF focus HDR and CoC", focus.packed);
                    list.add("glTF near bokeh", focus.nearLayer);
                    list.add("glTF far bokeh", focus.farLayer);
                }
            }
            if (_droplets.resolved && _displayInputs.textures[0] == _droplets.resolved)
                list.add("glTF lens droplets", _droplets.resolved);
            if (_gradeLut)
                list.add("glTF color grading LUT", _gradeLut);
            const auto& targets = _bloom.targets;
            for (size_t i = 0; i < targets.levels.size(); ++i)
                if (targets.levels[i])
                    list.add(std::format("glTF bloom {}", i), targets.levels[i]);
            if (targets.lens)
                list.add("glTF lens streaks and ghosts", targets.lens);
            if (_meter.history)
            {
                list.add("glTF exposure histogram", _meter.histogram);
                list.add("glTF exposure history", _meter.history);
                list.add("glTF metered exposure", _meter.slots[_frameIndex].buffer);
            }
            list.add(_scene.stats.split ? "glTF static shadow" : "glTF sun shadow", _shadow);
            if (_scene.localShadowAtlas() && _renderer.weather.active())
                list.add(_scene.localShadowWeight() > 0.f ? "glTF local shadows and rain shelter" : "glTF rain shelter",
                         _scene.localShadowAtlas());
            else if (_scene.localShadowAtlas() && _scene.localShadowWeight() > 0.f)
                list.add("glTF local shadow atlas", _scene.localShadowAtlas());
            if (_atlas)
                list.add("glTF cascaded shadow atlas", _atlas);
            if (_scene.combinedShadow())
                list.add("glTF combined shadow", _scene.combinedShadow());
            if (_scene.waterTargets.planar)
            {
                list.add("glTF planar water reflection", _scene.waterTargets.planar);
                list.add("glTF planar reflection depth", _scene.waterTargets.planarDepth);
                if (_scene.waterTargets.reprojected)
                    list.add("glTF reprojected reflection", _scene.waterTargets.reprojected);
            }
            if (_scene.waterTargets.air)
            {
                list.add("glTF underwater air view", _scene.waterTargets.air);
                list.add("glTF underwater air depth", _scene.waterTargets.airDepth);
            }
            const auto& bottom = _scene.waterTargets.bottomScale;
            const auto& shore = _scene.waterTargets.shoreScale;
            if (bottom.spareColor)
            {
                list.add("glTF cached bottom", bottom.spareColor);
                list.add("glTF cached bottom depth", bottom.spareDepth);
            }
            if (shore.spareColor)
            {
                list.add("glTF cached shore", shore.spareColor);
                list.add("glTF cached shore depth", shore.spareDepth);
            }
            if (_scene.waterTargets.waterline)
                list.add("glTF waterline refraction", _scene.waterTargets.waterline);
            if (_scene.waterTargets.shafts)
                list.add("glTF underwater light shafts", _scene.waterTargets.shafts);
            if (_scene.waterTargets.scattered)
                list.add("glTF underwater scattering", _scene.waterTargets.scattered);
            if (_scene.waterTargets.snapshot)
                list.add("glTF water HDR and linear depth", _scene.waterTargets.snapshot);
            if (_scene.waterTargets.clouds)
                list.add("glTF water mirrored clouds", _scene.waterTargets.clouds);
            if (_environment.panorama)
                list.add("glTF HDR panorama", _environment.panorama);
            if (_environment.ready)
            {
                if (_environment.bakedSky && _environment.skyView)
                    list.add("glTF sky view LUT", _environment.skyView);
                if (_environment.clouds.noiseReady)
                    list.add("glTF cloud noise", _environment.clouds.noise);
                if (_environment.clouds.cachedShadow)
                    list.add("glTF cloud shadow transmission", _environment.clouds.shadow);
                if (_environment.clouds.layer)
                    list.add("glTF cloud scattering and transmission", _environment.clouds.layer);
                list.add("glTF environment", _environment.source);
                list.add("glTF irradiance", _environment.diffuse);
                list.add("glTF GGX prefilter", _environment.specular);
                list.add("glTF BRDF lookup", _environment.brdf);
            }
            if (_environment.capture)
            {
                list.add("glTF local reflection 0", _environment.probes[0].filtered);
                list.add("glTF local reflection 1", _environment.probes[1].filtered);
                list.add("glTF probe capture", _environment.capture);
                list.add("glTF probe shadow", _environment.shadow);
            }
            const bool sharedSSR = _ibl && _ssr && !maskView();
            const bool activeGI = ssgiActive();
            const bool activeAO = _gtao && (_ao.show || _ao.strength > 0.f) && !contactView() && !volumeView();
            const bool activeContact = _contacts && (_contact.show || _contact.strength > 0.f) &&
                                       !(_gtao && _ao.show) && !volumeView();
            if (_volumetrics && (_volume.debug() || (_volume.density > 0.f && !maskView())) &&
                _volume.targets.visibility)
            {
                list.add("glTF volume visibility and distance", _volume.targets.visibility);
                if (_volume.targets.local && _volume.localWeight(_scene) > 0.f)
                    list.add("glTF local scattering", _volume.targets.local);
                if (!sharedSSR && !activeAO && !activeContact && !activeGI)
                    list.add("glTF volume depth", _scene.stats.temporal ? _scene.occlusion.depth : _volume.targets.depth);
            }
            if (activeContact && _contact.targets.sunlight)
            {
                const auto& t = _contact.targets;
                list.add("glTF contact sunlight", t.sunlight);
                if (!sharedSSR && !activeAO)
                {
                    list.add("glTF contact depth", _scene.stats.temporal ? _scene.occlusion.depth : t.depth);
                    list.add("glTF contact normals", t.normals);
                }
            }
            if (activeAO && _ao.targets.raw)
            {
                const auto& t = _ao.targets;
                list.add("glTF GTAO raw", t.raw);
                list.add("glTF GTAO diffuse indirect", t.indirect);
                if (t.frames)
                    list.add("glTF GTAO history", t.history[(t.frames - 1) & 1]);
                if (!sharedSSR)
                {
                    list.add("glTF GTAO depth", _scene.stats.temporal ? _scene.occlusion.depth : t.depth);
                    list.add("glTF GTAO normals", t.normals);
                    if (t.frames && !_antialiasing.targets.frames)
                    {
                        list.add("glTF motion vectors", t.motion);
                        list.add("glTF previous transforms", _ao.transforms.previousTransforms);
                    }
                }
            }
            if (activeGI && _gi.targets.raw)
            {
                const auto& t = _gi.targets;
                list.add("glTF SSGI receiver", t.receiver);
                list.add("glTF SSGI raw", t.raw);
                list.add("glTF SSGI filtered", t.history[t.frames ? (t.frames - 1) & 1 : 0]);
                if (!sharedSSR && !activeAO && !activeContact)
                {
                    list.add("glTF SSGI depth", _scene.stats.temporal ? _scene.occlusion.depth : t.depth);
                    list.add("glTF SSGI normals", t.normals);
                }
                if (!sharedSSR && !_antialiasing.targets.frames && !_ao.targets.frames && t.frames)
                {
                    list.add("glTF motion vectors", t.motion);
                    list.add("glTF previous transforms", _gi.transforms.previousTransforms);
                }
            }
            if (sharedSSR && _reflections.targets.resolved)
            {
                const auto& t = _reflections.targets;
                list.add("glTF SSR depth", _scene.stats.temporal ? _scene.occlusion.depth : t.depth);
                list.add("glTF SSR min depth", t.pyramid);
                list.add("glTF SSR response", t.response);
                list.add("glTF SSR normals", t.normals);
                list.add("glTF SSR specular", t.specular);
                list.add("glTF SSR resolved", t.resolved);
                if ((_reflections.usesMotion() || _antialiasing.targets.frames || _ao.targets.frames || _gi.targets.frames) && t.motion)
                {
                    list.add("glTF motion vectors", t.motion);
                    list.add("glTF previous transforms", _reflections.transforms.previousTransforms);
                }
                if (_reflections.filter != SSRFilter::None && t.receiver)
                    list.add("glTF SSR receiver", t.receiver);
                if (t.frames)
                    list.add("glTF SSR history", t.history[(t.frames - 1) & 1]);
            }
            const auto& taa = _antialiasing.targets;
            if (taa.frames)
            {
                const auto index = (taa.frames - 1) & 1;
                if (taa.displayMotion)
                    list.add("glTF TSR display motion", taa.displayMotion);
                list.add("glTF TAA history", taa.color[index]);
                list.add("glTF TAA depth", taa.depth[index]); // G contains the history weight.
                if (!_ibl || !_ssr)
                {
                    list.add("glTF motion vectors", taa.motion);
                    list.add("glTF previous transforms", _antialiasing.transforms.previousTransforms);
                }
            }
            if (_terrain)
            {
                if (!_terrain->splatFile.empty())
                    list.add("Terrain splat", _scene.groundMaps[0]);
                list.add("Terrain detail", _scene.groundMaps[1]);
                if (_scene.impostorPixels > 0.f && _terrain->grove)
                {
                    const auto inspect = [&](const Grove::Species& species, bool tree)
                    {
                        if (!species.limit)
                            return;
                        const auto& m = _scene.materials[_scene.ranges[species.mesh].impostorMaterial];
                        list.add(tree ? "Tree impostor" : "Bush impostor", m.albedo);
                        list.add(tree ? "Tree impostor normals" : "Bush impostor normals", m.normal);
                    };
                    inspect(_terrain->grove->trees, true);
                    inspect(_terrain->grove->bushes, false);
                }
            }
            if (_scene.occlusion.pyramid)
            {
                list.add(_scene.stats.temporal ? "glTF camera depth" : "glTF depth prepass", _scene.occlusion.depth);
                list.add("glTF Hi-Z pyramid", _scene.occlusion.pyramid);
            }
        }

        void releasePilot(BoatAutopilot::Mode reason)
        {
            _avoid.reset();
            if (reason != BoatAutopilot::NoPath)
                _radar.navigation.reset();
            _pilot.mode = reason;
            _buoyancy.settings.throttle = _buoyancy.settings.rudder = 0.f;
        }

        void togglePilot()
        {
            auto& helm = _buoyancy.settings;
            if (_pilot.active() || _pilot.mode == BoatAutopilot::Docked)
                releasePilot(BoatAutopilot::Manual);
            else
            {
                helm.steering = true;
                helm.throttle = helm.rudder = 0.f;
                _avoid.reset();
                _radar.navigation.reset();
                _pilot.engage(helm.boat);
            }
        }

        const char* pilotStatus() const
        {
            if (_pilot.active() && _traffic.junctions.status(_buoyancy.settings.boat).holding())
                return "AP WAIT";
            if (_avoid.avoiding)
                return _avoid.stopping ? "AP STOP" : "AP AVOID";
            if (_pilot.active() && _pilot.aligning)
                return "AP ALIGN";
            if (_radar.pathBlocked() && (_radar.settings.hybrid || _radar.finalDock()) && _radar.navigation.hybrid.limited)
                return "AP LIMIT";
            if (!_radar.navigation.hybrid.samples.empty())
                return _pilot.astern() ? "AP REV" : "AP HYBRID";
            if (_pilot.active() && _traffic.settings.network.steers() && _pilot.turn.curvature > 0.f)
                return "AP TURN";
            if (_radar.navigation.detour())
                return "AP A*";
            return _pilot.status();
        }

        void steerPilot(float dt)
        {
            if (!_pilot.active())
                return;
            auto& helm = _buoyancy.settings;
            if (size_t(helm.boat) >= _buoyancy.bodies.size())
                return releasePilot(BoatAutopilot::Unsafe);

            const auto& hull = _buoyancy.bodies[helm.boat];
            if (!hull.wet || !hull.visible || hull.blocked || hull.impact)
                return releasePilot(BoatAutopilot::Unsafe);

            const auto& itinerary = _radar.updateRoute(_scene, hull, helm.boat);
            const auto box = hull.footprint();
            vec2 normal;
            if (!Buoyancy::navigable(_scene, box, hull.keel, normal))
                return releasePilot(BoatAutopilot::Unsafe);

            const auto* guidance = &itinerary;
            const bool docking = _radar.finalDock();
            if (_radar.navigation.current(itinerary) &&
                docking != (_radar.navigation.hybrid.docking() && !_radar.navigation.hybrid.samples.empty()))
            {
                _radar.navigation.reset();
                _avoid.reset();
            }
            if (_radar.settings.pathfinding || docking)
            {
                auto& nav = _radar.navigation;
                const auto previous = nav.hybrid.revision;
                guidance = nav.follow(_scene, hull, itinerary, dt, _radar.settings.hybrid || docking,
                                      _pilot.cruise, _radar.settings.arrival,
                                      docking ? _radar.settings.dockHeading : -1.f, _traffic.settings.channel,
                                      _traffic.settings.network);
                if (nav.hybrid.revision != previous)
                    _avoid.reset();
                if (!guidance)
                    return releasePilot(BoatAutopilot::NoPath);
            }
            else if (!_avoid.enabled && !_radar.clearLeg())
                return releasePilot(BoatAutopilot::Unsafe);
            if (_traffic.waitAtJunction(helm.boat, _radar.navigation, box, _pilot))
            {
                const auto command = BoatTraffic::brake(box, hull.speed, _scene.interaction.current, _buoyancy.drive());
                helm.throttle = command.x;
                helm.rudder = command.y;
                return;
            }
            const auto& route = *guidance;
            auto& navigation = _radar.navigation;
            const auto* path = navigation.hybrid.samples.empty() ? nullptr : &navigation.hybrid;

            const vec2 flow = _scene.interaction.current;
            using Vessel = BoatAvoidance::Vessel;
            const auto kind = _traffic.active || _traffic.settings.colregs ? Vessel::Powered : Vessel::Drifting;
            const Vessel own{box, hull.speed, hull.yawRate, kind, size_t(helm.boat), _pilot.cruise};
            if (!_avoid.enabled || !route.pending())
                _avoid.reset();
            else if (_avoid.due(route, dt))
            {
                _traffic.observe(_avoid, _buoyancy, helm.boat);
                const auto safe = [&](const Hulls::Box& candidate)
                {
                    return Buoyancy::navigable(_scene, candidate, hull.keel, normal);
                };
                _avoid.plan(_pilot, route, own, _buoyancy.drive(), flow, _radar.settings.arrival, safe, path,
                            _traffic.junctions.status(helm.boat).departure);
            }

            vec2 command = _pilot.step(route, box.right, hull.speed, flow, hull.yawRate,
                                       helm.drag, _buoyancy.fullSpeed(), _radar.settings.arrival, dt, path);
            if (path)
            {
                navigation.cursor = _pilot.cursor;
                if (dot(hull.speed - flow, Hulls::perpendicular(box.right)) > .02f)
                    ++navigation.asternFrames;
            }
            if (_pilot.mode == BoatAutopilot::Docked)
            {
                if (_avoid.avoiding)
                    _pilot.mode = BoatAutopilot::Following;
                else
                    _radar.finishDock();
            }
            if (!_pilot.active())
            {
                _avoid.reset();
                _radar.navigation.reset();
            }
            else if (_avoid.controls())
                command = _avoid.command(own, _buoyancy.drive(), flow, _pilot.cruise);
            helm.throttle = command.x;
            helm.rudder = command.y;
        }

        void update(float dt) override
        {
            auto& motion = _buoyancy.settings;
            _buoyancy.keyboard = {};
            if (motion.enabled && motion.steering && _scene.groundShading.water.y > 0.f &&
                !_scene.interaction.objects.empty())
            {
                auto* input = getKeys();
                _buoyancy.keyboard = vec2(input[GLFW_KEY_UP] - input[GLFW_KEY_DOWN],
                                           input[GLFW_KEY_RIGHT] - input[GLFW_KEY_LEFT]);
                // The camera still owns WASD and the mouse.
                input[GLFW_KEY_UP] = input[GLFW_KEY_DOWN] = false;
                input[GLFW_KEY_RIGHT] = input[GLFW_KEY_LEFT] = false;
            }
            if (_cameraRecorder.playing())
                _boatCamera.active = BoatCamera::Free;
            else if (_boatCamera.active == BoatCamera::Free)
                moveCamera(_camera, dt);
            else if (getMouseButtons()[GLFW_MOUSE_BUTTON_RIGHT])
            {
                auto& view = _boatCamera.settings;
                view.orbit = std::remainder(view.orbit + getXChange() * .25f, 360.f);
                view.height = std::clamp(view.height - getYChange() * .003f, .1f, 2.f);
            }
            if (_renderer.weather.rain > 0.f || _scene.groundShading.water.y > 0.f)
                _renderer.weather.seconds += dt;
            if (_scene.groundShading.water.y > 0.f)
                _scene.particleSeconds += dt * _scene.groundShading.particleSpeed;
            if (_scene.wind.active())
                _scene.wind.seconds += dt * _windSpeed;
            if (_ibl && _environment.cloudy())
                _environment.clouds.offset += normalize(vec2(3.f, -1.f)) * (_cloudSpeed * dt);
            if (_spin)
            {
                auto& angle = _edits[_selected].rotation.y;
                angle = std::fmod(angle + 35.f * dt, 360.f);
                apply(_selected);
            }
        }

        void applyLightPreset(LightPreset preset)
        {
            using Type = InstancedScene::LocalLight::Type;
            const auto point = preset == LightPreset::Points || preset == LightPreset::Mixed ? Type::Point : Type::Off;
            const auto spot = preset == LightPreset::Spots || preset == LightPreset::Mixed ? Type::Spot : Type::Off;
            // Keep the lights fixed in world space while the model rotates.
            // In the gallery the point lights sit just inside the two softboxes.
            const float scale = _room ? 1.f : 2.f;
            const float power = scale * scale;
            _scene.lights = {{
                {point, vec3(-1.32f, .12f, .48f) * scale, 2.45f * scale, {1.f, .26f, .065f}, 3.2f * power},
                {point, vec3(1.32f, .12f, .48f) * scale, 2.45f * scale, {.08f, .48f, 1.f}, 3.8f * power},
                {spot, vec3(-.72f, .91f, .83f) * scale, 3.1f * scale, {1.f, .68f, .35f}, 6.f * power,
                 vec3(-.21f, -.15f, .16f) * scale, 12.f, 27.f},
                {spot, vec3(.87f, .91f, -.32f) * scale, 3.1f * scale, {.27f, .56f, 1.f}, 5.f * power,
                 vec3(.48f, -.62f, .44f) * scale, 14.f, 30.f}
            }};
            linkPanels();
        }

        void linkPanels()
        {
            _scene.lights[0].emissionMaterial = _linkPanels ? _panels.amber : -1;
            _scene.lights[1].emissionMaterial = _linkPanels ? _panels.blue : -1;
        }

        void emissionControls()
        {
            if (!ImGui::TreeNode("Emissive materials"))
                return;

            auto& e = _scene.emission;
            ImGui::SliderInt("Material (-1 = all)", &e.material, -1, int(_scene.materials.size()) - 1,
                             "%d", ImGuiSliderFlags_AlwaysClamp);
            if (e.material >= 0)
            {
                const auto& base = _scene.materials[e.material].factors.emissionCutoff;
                ImGui::TextDisabled("Source RGB  %.2f  %.2f  %.2f", base.x, base.y, base.z);
            }
            ImGui::SliderFloat("Emission strength", &e.strength, 0.f, 16.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::ColorEdit3("Emission tint", value_ptr(e.tint), ImGuiColorEditFlags_Float);
            if (_room)
            {
                ImGui::TextDisabled("Amber panel %d   Blue panel %d", _panels.amber, _panels.blue);
                if (ImGui::Checkbox("Link side lights to panels", &_linkPanels))
                    linkPanels();
            }
            if (ImGui::Button("Reset emission"))
                e = {};
            ImGui::TreePop();
        }

        void localLightControls()
        {
            if (!ImGui::TreeNode("Local lights"))
                return;

            for (int i = 0; i < IM_ARRAYSIZE(lightModes); ++i)
            {
                if (i)
                    ImGui::SameLine();
                if (ImGui::Button(lightModes[i]))
                    applyLightPreset(LightPreset(i));
            }
            ImGui::SliderFloat("Local intensity", &_scene.lightIntensity, 0.f, 4.f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Local shadows", &_scene.localShadowStrength, 0.f, 1.f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            if (_scene.stats.localFaces)
                ImGui::TextDisabled("Atlas  %u faces  %u draws  %s  %u builds", _scene.stats.localFaces,
                                    _scene.stats.localDraws, _scene.stats.localReused ? "cached" : "updated",
                                    _scene.localShadowBuilds());
            ImGui::SliderInt("Light slot", &_selectedLight, 0, int(_scene.lights.size()) - 1, "%d",
                             ImGuiSliderFlags_AlwaysClamp);
            auto& light = _scene.lights[_selectedLight];
            using Type = InstancedScene::LocalLight::Type;
            int type = int(light.type);
            if (ImGui::Combo("Type", &type, "Off\0Point\0Spot\0"))
                light.type = Type(type);
            if (light.type != Type::Off)
            {
                ImGui::DragFloat3("Position", value_ptr(light.position), .01f);
                ImGui::ColorEdit3("Linear RGB", value_ptr(light.color), ImGuiColorEditFlags_Float);
                ImGui::SliderFloat("Intensity", &light.intensity, 0.f, 40.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("Range", &light.range, .05f, 12.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                if (light.type == Type::Spot)
                {
                    ImGui::DragFloat3("Aim at", value_ptr(light.target), .01f);
                    if (distance(light.position, light.target) < .0001f)
                        ImGui::TextDisabled("Move the target away from the light to enable the cone.");
                    ImGui::SliderFloat("Inner cone", &light.innerDegrees, 0.f, light.outerDegrees - .5f,
                                       "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Outer cone", &light.outerDegrees, light.innerDegrees + .5f, 89.f,
                                       "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
                }
            }
            ImGui::TreePop();
        }

        void filteringControls()
        {
            static constexpr const char* levels[] = {"1x (trilinear)", "2x", "4x", "8x", "16x"};
            int level = int(textureTable.level);
            const bool afChanged = ImGui::Combo("Material AF", &level, levels, int(textureTable.filters.size()));
            if (afChanged)
            {
                textureTable.level = uint32_t(level);
                _requestedAF = 1u << level;
                materialAnisotropy = float(_requestedAF);
                _scene.invalidateShadowMap();
                _environment.invalidateProbes();
                _ao.resetHistory();
                _gi.resetHistory();
            }
            if (_requestedAF > materialAnisotropy)
                ImGui::TextDisabled("Device limit: %.0fx (requested %ux)", materialAnisotropy, _requestedAF);

            bool automatic = !_renderer.mipBias;
            const auto previous = _renderer.mipBias;
            if (ImGui::Checkbox("Automatic mip LOD bias", &automatic))
            {
                if (automatic)
                    _renderer.mipBias.reset();
                else
                    _renderer.mipBias = _renderer.cameraMipBias(color->extent, extent);
            }
            if (_renderer.mipBias)
                ImGui::SliderFloat("Mip LOD bias", &*_renderer.mipBias, -1.f, 1.f, "%+.3f", ImGuiSliderFlags_AlwaysClamp);
            else
                ImGui::TextDisabled("Camera bias %+.3f", _renderer.cameraMipBias(color->extent, extent));

            // Manual edits invalidate history. Automatic DRS changes retain
            // the display history and use the normal four-frame TSR recovery.
            if (afChanged || previous != _renderer.mipBias)
            {
                _filterRaster = {};
                _scene.resetHistory();
                _reflections.resetHistory();
                _antialiasing.resetHistory();
            }
        }

        vec3 sunDirection() const
        {
            const auto angle = radians(_azimuth);
            return normalize(vec3(cos(angle), _elevation, sin(angle)));
        }

        Result<> prepareView() override
        {
            if (_drs.enabled)
                EX_TRY(selectResolution());

            const auto raster = color->extent;
            if (_filterRaster.width != raster.width || _filterRaster.height != raster.height)
            {
                _filterRaster = raster;
                std::printf("glTF filtering | AF %.0fx requested %u | bias %s effective %.4f | raster %ux%u\n",
                            materialAnisotropy, _requestedAF, _renderer.mipBias ? "manual" : "auto",
                            _renderer.cameraMipBias(raster, extent), raster.width, raster.height);
            }

            // Spin marks its subtree temporarily. Preserve explicit mobility on stop or selection change.
            if (_spinning && (!_spin || *_spinning != _selected))
            {
                _scene.setDynamicCaster(*_spinning, _edits[*_spinning].dynamicCaster);
                _spinning.reset();
            }
            if (_spin && !_spinning)
            {
                _scene.setDynamicCaster(_selected, true);
                _spinning = _selected;
            }

            // Playback drives streaming. Recording a tracked camera must
            // instead wait for this frame's collision and buoyancy solve.
            _trackedFocus = 0.f;
            if (_cameraRecorder.playing())
                _cameraCut = _cameraRecorder.apply(_camera.Pose(), false, &_trackedFocus);
            if (_window)
                EX_TRY(streamTerrain(_camera.getCameraPosition()));
            const auto& helm = _buoyancy.settings;
            const bool manual = !helm.enabled || !helm.steering || helm.boat != _pilot.boat ||
                                _buoyancy.keyboard != vec2(0.f);
            if (_pilot.active() && manual)
                releasePilot(BoatAutopilot::Manual);
            else if (!_pilot.active() && _pilot.mode != BoatAutopilot::Off && manual)
                _pilot.mode = BoatAutopilot::Manual;
            if (_pilot.active() && (_scene.interaction.objects.empty() || _scene.groundShading.water.y <= 0.f))
                releasePilot(BoatAutopilot::Unsafe);
            if (_pilot.mode == BoatAutopilot::Docked && !_radar.atBerth())
                releasePilot(BoatAutopilot::Manual);
            if (!helm.enabled || _scene.interaction.objects.empty())
                _traffic.reset(_buoyancy);
            _navigationDebug.begin(helm);
            _buoyancy.update(_scene, _renderer.weather.seconds, delta, [&](float step)
            {
                _avoid.rules.enabled = _traffic.settings.colregs;
                _traffic.playerCruise = _pilot.active() ? _pilot.cruise : 0.f;
                _traffic.coordinate(_buoyancy, _radar.navigation, _avoid, _scene.interaction.current, step);
                steerPilot(step);
                _buoyancy.moored = _pilot.mode == BoatAutopilot::Docked;
                _traffic.update(_scene, _buoyancy, step);
                if (_navigationDebug.enabled)
                    _navigationDebug.observe(_buoyancy, _radar.navigation, _pilot, _traffic);
            });
            // An impact on the final substep would be reset by the next beginFrame.
            if (_pilot.active() && size_t(helm.boat) < _buoyancy.bodies.size())
            {
                const auto& hull = _buoyancy.bodies[helm.boat];
                if (hull.impact || hull.blocked)
                    releasePilot(BoatAutopilot::Unsafe);
            }
            if ((_pilot.mode == BoatAutopilot::Arrived || _pilot.mode == BoatAutopilot::NoRoute) && _radar.hasTarget())
                _pilot.mode = BoatAutopilot::Manual;
            if (_pilot.mode == BoatAutopilot::NoPath && !_radar.pathBlocked())
                _pilot.mode = BoatAutopilot::Manual;
            if (_pilot.mode == BoatAutopilot::Manual)
                _radar.navigation.reset();
            if (!_cameraRecorder.playing() && !_lessonCamera)
            {
                const bool cut = _boatCamera.update(_camera.Pose(), _scene, _buoyancy, delta);
                if (_boatCamera.active != BoatCamera::Free)
                    _trackedFocus = _boatCamera.focus;
                _cameraCut = _cameraRecorder.apply(_camera.Pose(), cut, &_trackedFocus);
            }
            _dashboard.update(_buoyancy, _scene, delta);
            if (_navigationDebug.enabled)
            {
                if (helm.enabled && _scene.groundShading.water.y > 0.f && !_scene.interaction.objects.empty())
                    _navigationDebug.observe(_buoyancy, _radar.navigation, _pilot, _traffic);
                _navigationDebug.finish();
                if (_ui.visible)
                    _navigationDebug.draw(sceneProjection() * _camera.CalculateViewMatrix(),
                                          _scene.groundShading.water.x, _traffic.junctions);
            }
            const bool showHud = _ui.visible && _dashboard.enabled(_buoyancy.settings);
            if (showHud)
                _dashboard.draw(pilotStatus());
            _radar.draw(_scene, _buoyancy, _dashboard, _avoid, _traffic, showHud, delta);
            return {};
        }

        mat4 sceneProjection()
        {
            return perspectiveNO(radians(verticalFov), float(width()) / height(), _reflections.nearPlane, cameraFar);
        }

        Result<> drawSample() override
        {
            const auto projection = sceneProjection();
            const auto camera = _camera.CalculateViewMatrix();
            const float subject = _trackedFocus > 0.f ? _trackedFocus : -camera[3].z;
            _dof.focus = _dof.settings.follow ? std::clamp(subject, .1f, cameraFar) : _dof.settings.distance;
            const float focalScale = .5f * std::abs(projection[1][1]);
            const SceneView view{.stableVP = projection * camera,
                                 .eye = _camera.getCameraPosition(),
                                 .focalPixels = focalScale * color->extent.height,
                                 .pixelBudget = _lod ? _lodPixels : 0.f};
            const auto& io = ImGui::GetIO();
            const auto water = _scene.groundShading.water;
            if (water.y > 0.f && !_radar.clicked && !io.WantCaptureMouse && ImGui::IsMouseClicked(0) &&
                io.DisplaySize.x > 0.f && io.DisplaySize.y > 0.f)
            {
                // Pick against the stable water plane, independent of TSR and jitter.
                const vec2 ndc(2.f * io.MousePos.x / io.DisplaySize.x - 1.f, 1.f - 2.f * io.MousePos.y / io.DisplaySize.y);
                const vec4 farPoint = inverse(view.stableVP) * vec4(ndc, 1.f, 1.f);
                const vec3 ray = vec3(farPoint) - view.eye * farPoint.w;
                if (std::abs(ray.y) > 1e-5f)
                {
                    const float distance = (water.x - view.eye.y) / ray.y;
                    if (distance > 0.f)
                    {
                        const vec3 point = view.eye + ray * distance;
                        _scene.interaction.click = vec2(point.x, point.z);
                    }
                }
            }
            const auto sun = sunDirection();
            const float radius = _window ? 9.5f : _terrain ? 3.4f : 2.2f;
            const auto anchor = _window ? _window->origin() : vec3(0);
            const float lightDistance = _window ? 12.f : 5.f;
            const auto light = glm::orthoRH(-radius, radius, -radius, radius, .1f, 2.f * lightDistance) *
                               lookAtRH(anchor + sun * lightDistance, anchor, vec3(0, 1, 0));
            clearColor(0, 0, 0, 0);
            SceneRenderer::Sun lighting{sun, light, _shadowLod ? _shadowTexels : 0.f};
            if (_pcss)
                lighting.angularRadius = radians(_pcssRadius);
            if (_csm)
            {
                if (!_atlas)
                {
                    VkPhysicalDeviceProperties props{};
                    vkGetPhysicalDeviceProperties(_physicalDevice, &props);
                    const auto& limits = props.limits;
                    const auto tile = std::min({6144u, limits.maxImageDimension2D, limits.maxFramebufferWidth,
                                                limits.maxViewportDimensions[0]}) / 3;
                    EX_ASSIGN(_atlas, texture({3 * tile, tile}, VK_FORMAT_D32_SFLOAT));
                }
                const vec3 forward(-camera[0].z, -camera[1].z, -camera[2].z);
                lighting.fitCascades(view.eye, forward, std::tan(radians(verticalFov * .5f)),
                                     float(width()) / height(), 2.f * radius, _atlas->extent.height, cascadeEnds);
                lighting.showCascades = _csmView;
            }
            const bool bake = _ibl && _environment.needsBake(lighting);
            _environment.yaw = radians(_yaw);
            _environment.clouds.visible = _showSky && !maskView() && !(_taa && _taaWeights);
            const auto noiseBuilds = _environment.clouds.builds;
            const auto shadowBuilds = _environment.clouds.shadowBuilds;
            if (!_ibl || !_ssr || bake)
                _reflections.resetHistory();
            if (!_gtao || bake)
                _ao.resetHistory();
            if (!_ssgi || bake)
                _gi.resetHistory();
            if (!_taa || bake)
                _antialiasing.resetHistory();
            auto* blur = sceneView() && !focusView() && _blur.settings.active() ? &_blur : nullptr;
            if (!blur || bake)
                _blur.resetHistory();
            EX_TRY(_renderer.forward(*this, _scene, view, lighting, _csm ? _atlas : _shadow, _draws,
                                     _ibl ? &_environment : nullptr, _ibl && _ssr ? &_reflections : nullptr,
                                     _taa ? &_antialiasing : nullptr, _gtao ? &_ao : nullptr,
                                     _contacts ? &_contact : nullptr, _volumetrics ? &_volume : nullptr,
                                     sceneView() && !blurView() && _dof.active() ? &_dof : nullptr, blur,
                                     _ssgi ? &_gi : nullptr));
            if (_ibl && _showSky)
                _skyRay = rotate(mat4(1), _environment.rotation(), vec3(0, 1, 0)) * inverse(projection * mat4(mat3(camera)));
            const auto& clouds = _environment.clouds;
            if (clouds.builds != noiseBuilds)
                std::printf("glTF clouds | cover %.3f | density %.4f | wind %.2f | shadows %d | noise builds %u | layer %ux%u\n",
                            clouds.coverage, clouds.density, _cloudSpeed, int(clouds.shadows), clouds.builds,
                            clouds.visible ? clouds.layer->extent.width : 0u,
                            clouds.visible ? clouds.layer->extent.height : 0u);
            if (clouds.shadowBuilds != shadowBuilds)
                std::printf("glTF cloud shadow | builds %u | map %ux%u | center %.0f %.0f\n", clouds.shadowBuilds,
                            clouds.shadow->extent.width, clouds.shadow->extent.height,
                            clouds.cachedShadow->center.x, clouds.cachedShadow->center.y);
            if (!_reported && _volumetrics && _volume.shafts() > 0.f)
                std::printf("glTF god rays | strength %.2f | cloud map %d\n", _volume.shafts(),
                            int(clouds.shadowBuilds != shadowBuilds));
            if (_ao.targets.frames == 1)
                std::printf("glTF temporal GTAO | history reset | camera cut %d\n", int(_cameraCut));
            if (_ao.targets.frames == 2)
                std::printf("glTF temporal GTAO | accumulating\n");
            if (_gi.targets.frames == 1)
                std::printf("glTF temporal SSGI | history reset | camera cut %d\n", int(_cameraCut));
            if (_gi.targets.frames == 2)
                std::printf("glTF temporal SSGI | accumulating\n");
            if (_antialiasing.targets.frames == 1)
                std::printf("glTF TAA | history reset | camera cut %d\n", int(_cameraCut));
            if (_antialiasing.targets.frames == 2)
            {
                std::printf("glTF TAA | accumulating | Halton %d | shared SSR velocity %d\n",
                            _antialiasing.targets.reconstruct ? 16 : 8, int(_ibl && _ssr));
                std::printf("glTF TAA settings | sharpness %.3f | anti-ghost %.3f | history %.3f | weights %d | stability %d\n",
                            _taaSharpness, _antialiasing.antiGhosting, _antialiasing.historyWeight, int(_taaWeights),
                            int(_antialiasing.stability));
            }
            if (_reflections.targets.frames == 1)
                std::printf("glTF temporal SSR | history reset | camera cut %d\n", int(_cameraCut));
            if (_reflections.targets.frames == 2)
                std::printf("glTF temporal SSR | reprojecting\n");
            if (bake)
            {
                const auto source = _environment.physicalSky ? (_environment.night ? "night sky" : "physical sky") :
                                    _environment.panorama ? "HDR" : "studio";
                std::printf("glTF IBL | %s | bake %u | intensity %.2f | yaw %.1f | GGX levels %u\n",
                            source, ++_bakes, _environment.intensity, degrees(_environment.rotation()),
                            _environment.specular->levels);
                if (_environment.physicalSky)
                    std::printf("glTF physical sky | elevation %.2f | azimuth %.2f | disc %d | LUT %ux%u\n",
                                degrees(std::atan(_elevation)), _azimuth, int(_showSky && _showSun),
                                _environment.skyView->extent.width, _environment.skyView->extent.height);
            }
            if (_ibl && _environment.mode != ProbeMode::Global && _environment.refreshed)
                std::printf("glTF probes | %s | refreshed %u | captures %u/%u\n",
                            _environment.mode == ProbeMode::Corrected ? "corrected" : "local",
                            _environment.refreshed, _environment.probes[0].captures, _environment.probes[1].captures);
            const auto& stats = _scene.stats;
            if (_renderer.weather.active() && _localHit != stats.localReused)
            {
                const auto& w = _renderer.weather;
                const auto size = _scene.localShadowAtlas()->extent;
                std::printf("glTF weather | wetness %.3f | rain %.3f | drops %u | atlas %ux%u | cached %d\n",
                            w.wetness, w.rain, w.rain > 0.f ? w.drops : 0u, size.width, size.height, int(stats.localReused));
            }
            if (_localHit != stats.localReused && (_scene.localShadowAtlas() || _scene.packedLights[0].w > 0.f))
            {
                std::printf("glTF local shadows | strength %.3f | faces %u | draws %u | cached %d | builds %u\n",
                            _scene.localShadowWeight(), stats.localFaces, stats.localDraws,
                            int(stats.localReused), _scene.localShadowBuilds());
                _localHit = stats.localReused;
            }
            if (_csm)
            {
                const auto rebuild = stats.split ? stats.staticMask : stats.shadowMask;
                for (uint32_t i = 0; i < stats.tileCount; ++i)
                    _updates[i] += (rebuild >> i) & 1u;
                if (_lastRebuild != rebuild)
                {
                    std::printf("glTF CSM | tile %u | rebuild mask %u | updates near/mid/far %zu/%zu/%zu\n",
                                _atlas->extent.height, rebuild, _updates[1], _updates[2], _updates[0]);
                    _lastRebuild = rebuild;
                }
            }
            else
            {
                _updates = {};
                _lastRebuild = ~0u;
            }
            if (_scene.cacheShadows)
            {
                const bool hit = stats.shadowReused || stats.staticReused;
                if (hit)
                    ++_cacheHits;
                else
                    ++_cacheBuilds;
                if (_cacheHits + _cacheBuilds <= 2 || hit != _lastHit)
                {
                    const char* mode = stats.shadowReused ? "reuse" : stats.staticReused ? "restore" : "render";
                    std::printf("glTF shadow cache | %s | hits %zu | builds %zu | shadow draws %u\n",
                                mode, _cacheHits, _cacheBuilds, stats.shadowDraws);
                    if (stats.split)
                        std::printf("glTF shadow split | static %u | dynamic %u | restored %d\n",
                                    stats.staticCasters, stats.dynamicCasters, int(stats.staticReused));
                }
                _lastHit = hit;
            }
            else
                _cacheHits = _cacheBuilds = 0;
            if (stats.temporal && stats.feedback && stats.late && !_reportedLate)
            {
                std::printf("glTF disocclusion | early %u | late %u | commands %u\n",
                            stats.early, stats.late, stats.lateCommands);
                _reportedLate = true;
            }
            if (stats.feedback && stats.groundMorphs && !_reportedMorph)
            {
                std::printf("glTF terrain morph | chunks %u | triangles %u\n", stats.groundMorphs, stats.groundTriangles);
                _reportedMorph = true;
            }
            if (stats.feedback && stats.fading && !_reportedFade)
            {
                std::printf("glTF fade | pairs %u | visible %u | targets %u/%u/%u | triangles %u\n",
                            stats.fading, stats.visible, _draws.levels[0], _draws.levels[1], _draws.levels[2],
                            _draws.triangles);
                _reportedFade = true;
            }
            if (!_reported && (!stats.indirect || (stats.shadowFeedback && !stats.seeded)))
            {
                if (_terrain)
                {
                    const auto& levels = stats.groundLevels;
                    std::printf("glTF chunks | %ux%u | LOD %u/%u/%u | triangles %u | morph %u\n",
                                HeightField::across, HeightField::across, levels[0], levels[1], levels[2],
                                stats.groundTriangles, stats.groundMorphs);
                    if (_terrain->grove)
                    {
                        const auto& trees = stats.groveLevels[0];
                        const auto& bushes = stats.groveLevels[1];
                        std::printf("glTF grove | %s | tree LOD %u/%u/%u | bush LOD %u/%u/%u\n",
                                    stats.indirect ? "GPU" : "CPU", trees[0], trees[1], trees[2],
                                    bushes[0], bushes[1], bushes[2]);
                        if (_scene.impostorPixels > 0.f)
                            std::printf("glTF impostors | limit %.1f px | trees %u | bushes %u\n",
                                        _scene.impostorPixels, trees[2], bushes[2]);
                    }
                }
                if (_grass)
                {
                    const auto& g = _scene.grass;
                    const auto& levels = stats.grassLevels;
                    std::printf("glTF grass | %s | patches %zu | tufts %u/patch | seed %u | height %.2f | LOD %u/%u/%u\n",
                                stats.indirect ? "GPU" : "CPU", _scene.grassNodes.size(), g.count(), g.seed, g.height,
                                levels[0], levels[1], levels[2]);
                }
                if (_tiled || !_depthMap.empty())
                    std::printf("glTF POM | %s | material %zu | depth %.4f | self-shadow %.3f\n",
                                _tiled ? "tiles" : "file", _depthMaterial, _renderer.parallaxDepth,
                                _renderer.parallaxSettings().y);
                std::printf("glTF emission | material %d | strength %.3f | linked %d\n",
                            _scene.emission.material, _scene.emission.strength, int(_linkPanels));
                std::printf("glTF local lights | %s | intensity %.3f\n",
                            lightModes[int(_lightPreset)], _scene.lightIntensity);
                std::printf("glTF specular AA %s\n", specularModes[int(_renderer.specularAA)]);
                if (_volumetrics && (volumeView() || !maskView()))
                    std::printf("glTF volumetrics | view %d | density %.3f | range %.2f | falloff %.2f | "
                                "anisotropy %.2f | shadows %d | local %.2f\n", int(_volume.view), _volume.density, _volume.range,
                                _volume.falloff, _volume.anisotropy, int(_volume.shadows), _volume.localWeight(_scene));
                if (_contacts && !(_gtao && _ao.show) && !volumeView())
                    std::printf("glTF contact shadows | view %d | length %.3f | thickness %.3f | strength %.3f\n",
                                int(_contact.show), _contact.length, _contact.thickness, _contact.strength);
                if (_gtao && !contactView() && !volumeView())
                    std::printf("glTF GTAO | temporal %d | view %d | radius %.3f | strength %.3f | history %.3f\n",
                                int(_ao.temporal), int(_ao.show), _ao.radius, _ao.strength, _ao.historyWeight);
                if (ssgiActive())
                    std::printf("glTF SSGI | temporal %d | view %d | radius %.3f | strength %.3f | history %.3f\n",
                                int(_gi.temporal), int(_gi.show), _gi.radius, _gi.strength, _gi.historyWeight);
                if (_ibl && _ssr && !maskView())
                {
                    std::printf("glTF SSR | %s | min depth levels %u | distance %.2f | thickness %.3f\n",
                                _reflections.showConfidence ? "confidence" : "resolve", _reflections.targets.pyramid->levels,
                                _reflections.maxDistance, _reflections.thickness);
                    std::printf("glTF SSR filter | %s\n", _reflections.filter == SSRFilter::Temporal ? "temporal" :
                                _reflections.filter == SSRFilter::Spatial ? "spatial" : "off");
                    if (_reflections.filter == SSRFilter::Temporal)
                        std::printf("glTF motion | supported %d | enabled %d | view %d\n",
                                    int(_canMotion), int(_reflections.usesMotion()), int(_reflections.showMotion));
                }
                std::printf("glTF culling | %s | commands per view %u | GPU supported %d | multi-draw %d\n",
                            stats.indirect ? "GPU indirect" : "CPU direct", stats.commands,
                            int(_scene.supportsGpuCulling()), int(_config.vulkan.features.multiDrawIndirect));
                std::printf("glTF bindless | supported %d | enabled %d | maps %u | camera %u/%u | shadow %u/%u\n",
                            int(_scene.supportsBindless()), int(stats.bindless), textureTable.size,
                            stats.cameraCommands, stats.commands, stats.shadowCommands, stats.shadowCapacity());
                std::printf("glTF Hi-Z | supported %d | enabled %d | occluded %u/%u | levels %u\n",
                            int(_scene.supportsHiZ()), int(stats.hiZ), stats.occluded, stats.depthInstances,
                            stats.hiZ ? _scene.occlusion.pyramid->levels : 0u);
                if (stats.temporal)
                    std::printf("glTF temporal | early %u | late %u | late commands %u\n",
                                stats.early, stats.late, stats.lateCommands);
                std::printf("glTF LOD | enabled %d | budget %.3f px | levels %u/%u/%u | triangles %u\n",
                            int(stats.cameraTolerance > 0), view.pixelBudget, _draws.levels[0], _draws.levels[1],
                            _draws.levels[2], _draws.triangles);
                if (_pcss)
                    std::printf("glTF PCSS | sun radius %.3f deg\n", _pcssRadius);
                std::printf("glTF shadow LOD | enabled %d | budget %.3f texels | levels %u/%u/%u | triangles %u\n",
                            int(stats.shadowLimit > 0), lighting.lodTexels, stats.shadowLevels[0],
                            stats.shadowLevels[1], stats.shadowLevels[2], stats.shadowTriangles);
                if (_csm)
                    for (auto i : {1u, 2u, 0u})
                    {
                        const auto& tile = stats.tiles[i];
                        std::printf("glTF CSM tile %u | limit %.6f | levels %u/%u/%u | triangles %u\n", i,
                                    tile.limit, tile.levels[0], tile.levels[1], tile.levels[2], tile.triangles);
                    }
                if (stats.smoothLod)
                    std::printf("glTF smooth LOD | hysteresis %.0f%% | duration %.0f ms\n",
                                100.f * _scene.transitions.hysteresis, _scene.transitions.durationMs);
                std::printf("glTF draws | camera %u/%u | shadow %u/%u\n",
                            _draws.draws, stats.visible, stats.shadowDraws, stats.shadowCasters);
                _reported = true;
            }
            // Playback has applied this frame's pose and forward() has resolved
            // camera cuts. Advance the lens even while a debug view is selected.
            _droplets.updateLens(_scene.groundShading, view.eye.y, vec4(vec3(camera[1]), 1.f / projection[1][1]),
                                 delta, _cameraCut);
            return prepareDisplay(focalScale * height());
        }

        bool contactView() const { return _contacts && _contact.show; }
        bool volumeView() const { return _volumetrics && _volume.debug(); }
        bool ssgiActive() const
        {
            return _ssgi && (_gi.show || _gi.strength > 0.f) && !contactView() && !(_gtao && _ao.show) && !volumeView();
        }
        bool maskView() const { return contactView() || (_gtao && _ao.show) || (_ssgi && _gi.show) || volumeView(); }

        bool reflectionView() const
        {
            return _ibl && _ssr && (_reflections.showConfidence ||
                                   (_reflections.usesMotion() && _reflections.showMotion));
        }

        bool sceneView() const
        {
            return !maskView() && !reflectionView() &&
                   !(_taa && _taaWeights) && !(_csm && _csmView);
        }

        bool focusView() const { return _dof.settings.enabled && _dof.settings.visualize; }

        bool blurView() const { return _blur.settings.diagnostic() && !focusView(); }

        Result<> prepareDisplay(float focalPixels)
        {
            auto& push = _displayPush;
            auto& inputs = _displayInputs;
            push = {};
            push.params.x = _exposure;
            inputs = {.textures = {result}};
            const bool automatic = _meter.settings.automatic && sceneView() && !focusView() && !blurView();
            if (_cameraCut || (!automatic && _meter.valid))
                _meter.reset();
            if (maskView())
            {
                const bool radiance = _volume.view == VolumeView::Scatter || _volume.view == VolumeView::Local;
                push.mode.y = int(!volumeView() || !radiance);
                return {};
            }
            const auto& taa = _antialiasing.targets;
            if (taa.frames)
            {
                inputs.textures[1] = taa.depth[(taa.frames - 1) & 1];
                push.params.w = _taaSharpness;
                push.mode.x = int(_taaWeights);
            }
            if (_ibl && _showSky)
            {
                // The shared IBL shader statically uses binding 7 even with the layer disabled.
                inputs.textures[2] = result;
                push.model = _skyRay;
                push.params.y = _environment.intensity;
                if (_environment.physicalSky)
                {
                    inputs.cube = _environment.source;
                    push.color = vec4(_environment.skySun, .00465f); // Apparent solar radius, about 0.266 degrees.
                    push.mode.z = int(_showSun) | (_environment.night ? 2 : 0);
                    if (_environment.night)
                        push.params.z = _environment.rotation();
                    if (_environment.cloudy() && _environment.clouds.visible)
                    {
                        inputs.textures[2] = _environment.clouds.layer;
                        push.mode.w = 1;
                    }
                }
                else
                {
                    // Reuse the GGX convolution for a soft studio or panorama background.
                    push.params.z = _skyBlur * float(_environment.specular->levels - 1);
                    inputs.cube = _skyBlur > 0.f ? _environment.specular : _environment.source;
                }
            }
            if (automatic)
            {
                if (!_meter.valid)
                    std::printf("glTF auto exposure | reset | compensation %.2f | dark %.2f | bright %.2f\n",
                                _meter.settings.compensation, _meter.settings.darkRate, _meter.settings.brightRate);
                EX_TRY(SceneRenderer::meterExposure(*this, _meter, inputs, push));
            }
            if (!sceneView())
                return {};

            if (_dof.active() && !blurView())
            {
                if (!_dof.targets.resolved)
                    std::printf("glTF DOF | focus %.3f | pupil %.1f | radius %.1f | hex %d | CoC %d\n",
                                _dof.focus, _dof.settings.pupil, _dof.settings.radius,
                                int(_dof.settings.hexagonal), int(focusView()));
                EX_TRY(SceneRenderer::resolveFocus(*this, _dof, inputs, push, focalPixels, _reflections.nearPlane, cameraFar));
                if (focusView())
                {
                    push.mode.y = 1;
                    return {};
                }
            }

            if (_blur.settings.active())
            {
                EX_TRY(SceneRenderer::resolveMotionBlur(*this, _blur, inputs, push));
                if (blurView())
                {
                    push.mode.y = 1;
                    return {};
                }
            }

            const auto& bloom = _bloom.settings;
            const bool preview = bloom.enabled && bloom.preview;
            if (!preview)
                EX_TRY(_renderer.resolveDroplets(*this, _droplets, inputs, push));
            const bool graded = _grade.enabled && _grade.strength > 0.f && !preview;
            if (bloom.active())
            {
                if (!_bloom.targets.levels.front())
                    std::printf("glTF HDR bloom | 6 levels | threshold %.3f | strength %.3f\n",
                                _bloom.settings.threshold, _bloom.settings.strength);
                if (_bloom.settings.useLens() && !_bloom.targets.lens)
                    std::printf("glTF lens | streaks %.3f | ghosts %.3f\n", _bloom.settings.streaks, _bloom.settings.ghosts);
                EX_TRY(SceneRenderer::prepareBloom(*this, _bloom, inputs, push));
            }
            if (graded)
                EX_TRY(SceneRenderer::prepareGrading(*this, _grade, _gradeLut, inputs));
            if (bloom.active() || graded)
            {
                const vec4 effects(bloom.strength, float(bloom.useLens()), float(preview), graded ? _grade.strength : 0.f);
                EX_ASSIGN(inputs.constants, writeUniforms(&effects, sizeof(effects)));
            }
            return {};
        }

        Result<> present() override
        {
            std::string shader = _displayInputs.cube ? "BistroSceneIBL" : "BistroScenePresent";
            if (_displayInputs.textures[1])
                shader += "TAA";
            if (_displayInputs.instances)
                shader += "Auto";
            if (_displayInputs.textures[3])
                shader += "Glow";
            if (_displayInputs.table[0])
                shader += "Graded";
            return fullscreen(shader + ".frag", _displayInputs, _displayPush);
        }

        struct Edit
        {
            mat4 rest;
            vec3 translation{0}, rotation{0}, scaling{1};
            bool visible = true;
            bool dynamicCaster{};
        };

        // Preserve the imported matrix (including shear) and apply editable local deltas.
        void apply(size_t id)
        {
            auto& graph = _scene.graph;
            const auto& edit = _edits[id];
            const bool root = !graph[id].parent;
            mat4 placement(1.f);
            if (root && _grid)
            {
                const auto cell = id / _treeSize;
                const int slot = cell == 0 ? 4 : int(cell <= 4 ? cell - 1 : cell);
                const vec3 center{1.25f * (slot % 3 - 1), 1.1f * (1 - slot / 3), 0};
                placement = scale(translate(placement, center), vec3(.30f));
            }

            const auto rotation = mat4_cast(quat(radians(edit.rotation)));
            const auto offset = translate(mat4(1), edit.translation);
            // The synthetic root rotates the fitted scene around its center, not the file origin.
            const bool fitted = root || ((_room || (_terrain && !_file.empty())) && id % _treeSize == 1);
            const auto local = fitted ? scale(offset * rotation, edit.scaling) * edit.rest
                                      : scale(offset * edit.rest * rotation, edit.scaling);
            graph.setLocal(id, placement * local);
            graph.setVisible(id, edit.visible && (!root || id == 0 || _grid));
        }

        Result<> layoutGrid()
        {
            auto& graph = _scene.graph;
            if (_grid && graph.size() == _treeSize)
            {
                // Duplicate only nodes and mesh references. The GPU geometry and materials stay shared.
                for (int copy = 1; copy < 9; ++copy)
                {
                    const auto base = graph.size();
                    for (size_t i = 0; i < _treeSize; ++i)
                    {
                        const auto parent = graph[i].parent;
                        const auto name = i ? graph[i].name : "Copy " + std::to_string(copy);
                        const auto rest = _edits[i].rest;
                        if (!graph.add(name, parent ? std::optional(base + *parent) : std::nullopt, rest))
                            return fail(ErrorKind::InvalidState, "Invalid grid hierarchy");
                        _edits.push_back({rest});
                    }
                    for (size_t i = 0; i < _objectCount; ++i)
                    {
                        auto object = _scene.objects[i];
                        object.node += base;
                        _scene.objects.push_back(object);
                    }
                }
            }

            if (!_grid && _selected >= _treeSize)
            {
                _selected %= _treeSize;
                _spin = false;
            }
            for (size_t i = 0; i < graph.size(); i += _treeSize)
                apply(i);
            return {};
        }

        void nodeEditor()
        {
            const auto& graph = _scene.graph;
            const auto label = [&](size_t id)
            {
                const auto& node = graph[id];
                return std::to_string(id) + "  " + (node.name.empty() ? "Node" : node.name);
            };
            const auto count = _grid ? graph.size() : _treeSize;
            if (ImGui::BeginCombo("Node", label(_selected).c_str()))
            {
                ImGuiListClipper clipper;
                clipper.Begin(int(count));
                while (clipper.Step())
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    {
                        ImGui::PushID(i);
                        if (ImGui::Selectable(label(i).c_str(), size_t(i) == _selected))
                        {
                            _selected = i;
                            _spin = false;
                        }
                        ImGui::PopID();
                    }
                ImGui::EndCombo();
            }

            const auto parent = graph[_selected].parent;
            if (parent)
            {
                if (ImGui::SmallButton("Parent"))
                {
                    _selected = *parent;
                    _spin = false;
                }
                ImGui::SameLine();
                ImGui::TextDisabled("%zu", *parent);
            }

            auto& edit = _edits[_selected];
            bool changed = ImGui::Checkbox("Visible", &edit.visible);
            ImGui::SameLine();
            ImGui::Checkbox("Spin Y", &_spin);
            if ((_scene.cacheShadows && _scene.splitShadows) || (_ibl && _environment.mode != ProbeMode::Global))
            {
                ImGui::SameLine();
                if (ImGui::Checkbox("Dynamic caster", &edit.dynamicCaster))
                    _scene.setDynamicCaster(_selected, _spin || edit.dynamicCaster);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Exclude this subtree from static probe captures. Spin Y does this automatically.");
            }
            changed |= ImGui::DragFloat3("Offset", value_ptr(edit.translation), .01f);
            changed |= ImGui::DragFloat3("Rotation", value_ptr(edit.rotation), .5f);
            changed |= ImGui::DragFloat3("Scale", value_ptr(edit.scaling), .01f, .01f, 20.f, "%.2f",
                                         ImGuiSliderFlags_AlwaysClamp);
            if (ImGui::Button("Reset node"))
            {
                _spin = false;
                edit = Edit{edit.rest};
                edit.dynamicCaster = (_room || (_terrain && !_file.empty())) && _selected % _treeSize == 1;
                _scene.setDynamicCaster(_selected, edit.dynamicCaster);
                changed = true;
            }
            if (changed)
                apply(_selected);
        }

        void probeControls()
        {
            int mode = int(_environment.mode);
            if (ImGui::Combo("Reflections", &mode, "Global\0Local\0Box projected\0"))
                _environment.mode = ProbeMode(mode);
            if (_environment.mode == ProbeMode::Global)
                return;

            ImGui::TextDisabled("Probe captures   %u / %u", _environment.probes[0].captures,
                                _environment.probes[1].captures);
            if (ImGui::TreeNode("Probe settings"))
            {
                ImGui::Combo("Probe", &_probeIndex, "Left\0Right\0");
                auto& box = _environment.probes[_probeIndex];
                ImGui::DragFloat3("Origin", value_ptr(box.origin), .01f);
                box.origin = clamp(box.origin, box.lower + .01f, box.upper - .01f);
                ImGui::DragFloat3("Box min", value_ptr(box.lower), .01f);
                ImGui::DragFloat3("Box max", value_ptr(box.upper), .01f);
                box.lower = min(box.lower, box.origin - .01f);
                box.upper = max(box.upper, box.origin + .01f);
                ImGui::SliderFloat("Edge fade", &box.fade, .01f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                if (ImGui::Button("Recapture both"))
                    _environment.invalidateProbes();
                ImGui::TreePop();
            }
        }

        Result<> drawGui() override
        {
            auto& hud = _dashboard;
            hud.viewerSize = {};
            const auto& io = ImGui::GetIO();
            if (_ui.visible && (_buoyancy.settings.enabled || hud.hideViewer) && !io.WantTextInput &&
                !io.KeyCtrl && !io.KeyAlt)
            {
                if (_buoyancy.settings.enabled && ImGui::IsKeyPressed(ImGuiKey_P, false))
                    togglePilot();
                if (ImGui::IsKeyPressed(ImGuiKey_H, false))
                {
                    if (io.KeyShift)
                        hud.hideViewer = !hud.hideViewer;
                    else if (_buoyancy.settings.enabled)
                        hud.mode = hud.enabled(_buoyancy.settings) ? BoatDashboard::Off : BoatDashboard::On;
                }
                if (_buoyancy.settings.enabled && hud.enabled(_buoyancy.settings))
                    _radar.shortcuts();
            }
            if (!hud.hideViewer)
                ImGui::SetNextWindowPos({16, 16}, ImGuiCond_FirstUseEver);
            bool changed = false;
            if (!hud.hideViewer && ImGui::Begin("glTF Viewer", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                hud.viewerPos = ImGui::GetWindowPos();
                hud.viewerSize = ImGui::GetWindowSize();
                if (_terrain)
                    ImGui::Text("Terrain %u x %u   %s", HeightField::cells + 1, HeightField::cells + 1,
                                _terrain->file.empty() ? "Hills" : _terrain->file.filename().string().c_str());
                if (!_file.empty())
                    ImGui::TextUnformatted(_file.filename().string().c_str());
                const size_t copies = _grid ? 9 : 1;
                ImGui::Text("%zu nodes  /  %zu meshes  /  %zu instances", copies * _treeSize,
                            _scene.ranges.size(), copies * _objectCount);
                ImGui::Text("%zu materials  /  %zu images  /  %u vertices", _scene.materials.size(),
                            _images, _scene.vertexCount);
                const auto& stats = _scene.stats;
                if (_terrain)
                {
                    const auto& levels = stats.groundLevels;
                    if (_window)
                    {
                        const auto& w = *_window;
                        ImGui::Text("Terrain stream   (%d, %d)   %zu pages   %u loaded   %u prefetched",
                                    w.center.x, w.center.y, w.pages.size(), w.loaded, w.prefetched);
                        ImGui::Text("New %u   Retained %zu   Upload %u pages (%.2f MiB)",
                                    w.replaced, w.pages.size() - w.replaced, w.uploads, w.bytes / 1048576.0);
                        if (_terrain->forest)
                            ImGui::Text("Forest   %u trees   %u / %d patches   %u rebuilt",
                                        w.forestTrees, w.forestVisible, Terrain::forestPatches, w.forestBuilt);
                        if (_terrain->horizon)
                        {
                            ImGui::Text("Horizon   %.0f units   %zu triangles", TerrainHorizon::outer, w.horizonIndices.size() / 3);
                            ImGui::SliderFloat("Distance fog", &_scene.groundShading.distanceFog, 0.f, .5f, "%.3f",
                                               ImGuiSliderFlags_AlwaysClamp);
                        }
                    }
                    ImGui::Text("Ground LOD %u / %u / %u   Morph %u   %u triangles",
                                levels[0], levels[1], levels[2], stats.groundMorphs, stats.groundTriangles);
                    auto& shading = _scene.groundShading;
                    if (shading.water.y > 0.f)
                    {
                        ImGui::Text("Water level %.3f   Shore height %.3f", shading.water.x, shading.water.y);
                        ImGui::SliderFloat("Lake ripples", &shading.water.z, 0.f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        auto& hits = _scene.interaction;
                        ImGui::SliderFloat2("Water current XZ", &hits.current.x, -1.f, 1.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                        if (ImGui::Button("Stop current"))
                            hits.current = {};
                        if (!_scene.interaction.objects.empty())
                        {
                            auto& motion = _buoyancy.settings;
                            ImGui::Checkbox("Buoyancy", &motion.enabled);
                            if (motion.enabled)
                            {
                                ImGui::SliderFloat("Draft fraction", &motion.draft, .05f, .9f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                                ImGui::SliderFloat("Wave response", &motion.response, 0.f, 3.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                                ImGui::SliderFloat("Water drag", &motion.drag, .1f, 12.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                                ImGui::TextDisabled("Afloat %u   Grounded %u   At bank %u", _buoyancy.afloat,
                                                    _buoyancy.grounded, _buoyancy.atBank);
                                ImGui::Checkbox("Hull collisions", &motion.collisions);
                                if (motion.collisions)
                                {
                                    ImGui::SliderFloat("Restitution", &motion.restitution, 0.f, 1.f, "%.2f",
                                                       ImGuiSliderFlags_AlwaysClamp);
                                    ImGui::TextDisabled("Impacts %u   Splashes %u   Peak closing speed %.3f",
                                                        _buoyancy.impacts, hits.collisionSplashes, _buoyancy.peakClosing);
                                }
                                if (ImGui::Checkbox("AI boat traffic", &_traffic.settings.enabled) && _traffic.settings.enabled)
                                    motion.collisions = motion.steering = true;
                                if (_traffic.settings.enabled)
                                {
                                    if (ImGui::Checkbox("COLREGs (powered boats)", &_traffic.settings.colregs))
                                    {
                                        _avoid.reset();
                                        for (auto& agent : _traffic.agents)
                                            agent.avoid.reset();
                                    }
                                    ImGui::SliderFloat("AI cruise speed", &_traffic.settings.speed, .05f, .6f, "%.2f U/s",
                                                       ImGuiSliderFlags_AlwaysClamp);
                                    ImGui::TextDisabled("AI vessels underway %u / %zu   Selected boat excluded",
                                                        _traffic.active, _traffic.agents.size());
                                    if (ImGui::TreeNode("Traffic routes"))
                                    {
                                        for (const auto& agent : _traffic.agents)
                                            ImGui::Text("Boat %02zu   %s   WP %zu/%zu   Laps %u", agent.index + 1,
                                                        agent.avoid.rules.focus.role != BoatRules::Clear ? agent.avoid.rules.label() :
                                                        agent.command ? (agent.avoid.avoiding ? "Avoid" : "Track") : "Idle",
                                                        agent.route.next + 1, agent.route.count, agent.laps);
                                        ImGui::TreePop();
                                    }
                                }
                                ImGui::Checkbox("Boat steering", &motion.steering);
                                bool automatic = _pilot.active() || _pilot.mode == BoatAutopilot::Docked;
                                if (ImGui::Checkbox("Autopilot (P)", &automatic))
                                    togglePilot();
                                ImGui::SameLine();
                                ImGui::TextDisabled("%s", pilotStatus());
                                _navigationDebug.controls();
                                auto& channel = _traffic.settings.channel;
                                auto& network = _traffic.settings.network;
                                bool chartChanged = ImGui::Checkbox("Navigation network", &network.enabled);
                                if (network.enabled)
                                {
                                    channel.enabled = false;
                                    if (network.links.empty() || ImGui::Button("Load fork demo"))
                                    {
                                        network.demo();
                                        chartChanged = true;
                                    }
                                    ImGui::SameLine();
                                    if (ImGui::Button("Load intersection"))
                                    {
                                        network.intersection();
                                        chartChanged = true;
                                    }
                                    ImGui::SameLine();
                                    if (ImGui::Button("Load corridor"))
                                    {
                                        network.corridor();
                                        chartChanged = true;
                                    }
                                    chartChanged |= ImGui::SliderFloat("Minimum turn radius", &network.turnRadius, 0.f, 2.f,
                                                                       "%.3f U", ImGuiSliderFlags_AlwaysClamp);
                                    chartChanged |= ImGui::Checkbox("Adaptive pursuit and cross-track correction", &network.pursuit);
                                    if (network.turnRadius > 0.f)
                                    {
                                        const auto& path = _radar.navigation.sailing;
                                        ImGui::TextDisabled("Radius %.3f   Connectors %u   Rejected %u   Peak curvature %.3f",
                                                            BoatFairwayCurve::radius(network.turnRadius, _pilot.cruise),
                                                            path.curves, path.rejected, path.peakCurvature);
                                    }
                                    else if (!network.pursuit)
                                        chartChanged |= ImGui::Checkbox("Curvature-aware turn control", &network.turnControl);
                                    if (network.steers())
                                    {
                                        const auto showPlan = [](size_t id, const BoatAutopilot& pilot)
                                        {
                                            if (pilot.active())
                                                ImGui::TextDisabled("Boat %02zu   Cruise %.2f   Limit %.2f   Curvature %.2f",
                                                                    id + 1, pilot.cruise, pilot.turn.speed, pilot.turn.curvature);
                                            if (pilot.mode == BoatAutopilot::Following && pilot.turn.lookahead > 0.f)
                                                ImGui::TextDisabled("Lookahead %.3f U   XTE %+.4f U   Correction %+.1f deg",
                                                                    pilot.turn.lookahead, pilot.turn.lateral,
                                                                    -glm::degrees(pilot.turn.correction));
                                        };
                                        showPlan(_buoyancy.settings.boat, _pilot);
                                        for (const auto& agent : _traffic.agents)
                                            showPlan(agent.index, agent.pilot);
                                    }
                                    chartChanged |= ImGui::Checkbox("Intersection reservations", &_traffic.settings.reservations);
                                    if (_traffic.settings.reservations)
                                    {
                                        if (!_traffic.settings.enabled)
                                            ImGui::TextDisabled("Enable AI boat traffic for coordination");
                                        chartChanged |= ImGui::Checkbox("Share compatible crossings", &_traffic.settings.sharedPassage);
                                        if (_traffic.settings.sharedPassage)
                                            chartChanged |= ImGui::Checkbox("Predictive junction scheduling", &_traffic.settings.predictive);
                                        if (_traffic.settings.sharedPassage && _traffic.settings.predictive)
                                        {
                                            chartChanged |= ImGui::Checkbox("Green wave speed control", &_traffic.settings.greenWave);
                                            if (_traffic.settings.greenWave)
                                            {
                                                chartChanged |= ImGui::Checkbox("Lookahead reservations", &_traffic.settings.lookahead);
                                                if (_traffic.settings.lookahead)
                                                    chartChanged |= ImGui::Checkbox("Adaptive lookahead", &_traffic.settings.adaptive);
                                            }
                                        }
                                        const auto& traffic = _traffic.junctions;
                                        if (traffic.predictive)
                                        {
                                            if (_traffic.settings.greenWave && !traffic.greenWave)
                                                ImGui::TextDisabled("Current exceeds steering reserve. Using predictive scheduling.");
                                            if (traffic.greenWave)
                                                ImGui::TextDisabled("Current %.3f / %.3f U/s   Exit guards %u   Re-entries %u",
                                                                    traffic.current.x, traffic.current.y, traffic.guards, traffic.reentries);
                                            ImGui::TextDisabled("Extensions %u   Recovery passes %u / %u",
                                                                traffic.extensions, traffic.cleared, traffic.handoffs);
                                            if (traffic.lookahead)
                                            {
                                                ImGui::TextDisabled("Next junction   Booked %u   Promoted %u   Deferred %u",
                                                                    traffic.booked, traffic.promoted, traffic.deferrals);
                                                ImGui::TextDisabled("Active %zu   Cancelled %u   Expired %u",
                                                                    traffic.slots.size(), traffic.cancelled, traffic.timedOut);
                                                if (traffic.adaptive)
                                                    ImGui::TextDisabled("Adaptive   Local passes %u", traffic.localPasses);
                                                for (const auto& slot : traffic.slots)
                                                    ImGui::TextDisabled("Boat %02zu   Next (%.2f, %.2f)   %.1f s left",
                                                                        slot.id + 1, slot.target.center.x, slot.target.center.y, slot.remaining);
                                            }
                                            for (const auto& agent : _traffic.agents)
                                                if (agent.recoveries)
                                                    ImGui::TextDisabled("Boat %02zu   Approach replans %u",
                                                                        agent.index + 1, agent.recoveries);
                                            const auto totals = traffic.totals();
                                            ImGui::TextDisabled("Passages %u   %.1f/min   Longest wait %.2f s",
                                                                traffic.passages, traffic.passagesPerMinute(), traffic.longestWait);
                                            ImGui::TextDisabled("Late grants %u   Rolling approaches %u", traffic.joined, traffic.approaches);
                                            ImGui::TextDisabled("Speed limited %.2f s   Stops %u   Slow %.2f s",
                                                                totals.paced, totals.stops, totals.stopped);
                                        }
                                        ImGui::TextDisabled("Shared batches %u / %u   Largest %u   Uncoordinated steps %u",
                                                            traffic.parallel, traffic.batches, traffic.maxBatch, traffic.uncoordinated);
                                        ImGui::TextDisabled("Queue peak %u   Releases %u   Timeouts %u",
                                                            traffic.peak, traffic.releases, traffic.expired);
                                        for (const auto& zone : traffic.zones)
                                        {
                                            ImGui::Text("Node %.2f %.2f%s", zone.center.x, zone.center.y,
                                                        zone.recovering ? "   Recovery" : "");
                                            if (traffic.predictive)
                                                for (const auto& grant : zone.grants)
                                                    ImGui::TextDisabled("Boat %02zu   Idle %.2f / %.2f s%s",
                                                                        grant.id + 1, grant.idle, grant.timeout,
                                                                        grant.extended ? "   Extended" : "");
                                            for (auto id : zone.line)
                                            {
                                                const auto state = traffic.status(id);
                                                ImGui::TextDisabled("Boat %02zu   %s   Total wait %.2f s", id + 1,
                                                                    state.approaching ? "Approach" : state.waiting() ? "Queued" :
                                                                    state.rank == 0 ? "Passing" : "Clearing", state.seconds);
                                                if (traffic.predictive && state.clear >= 0.f)
                                                    ImGui::TextDisabled("ETA %.2f s   Clear %.2f s   Rolling %.2f s",
                                                                        state.entry, state.clear, state.approachSeconds);
                                                if (state.speedLimit > 0.f)
                                                    ImGui::TextDisabled("Wave limit %.3f U/s", state.speedLimit);
                                            }
                                        }
                                    }
                                    const auto& route = _radar.navigation.sailing;
                                    ImGui::TextDisabled("A*   %zu fairways   %zu on route", network.links.size(), route.links.size());
                                    for (size_t i = 0; i < network.links.size(); ++i)
                                    {
                                        auto& link = network.links[i];
                                        ImGui::PushID(int(i));
                                        if (ImGui::TreeNode("Fairway", "Fairway %zu", i + 1))
                                        {
                                            ImGui::TextDisabled("A %.2f %.2f   B %.2f %.2f", link.channel.a.x,
                                                                link.channel.a.y, link.channel.b.x, link.channel.b.y);
                                            ImGui::TextDisabled("Bends use a quadratic Bezier control point");
                                            auto control = link.control;
                                            if (ImGui::DragFloat2("Curve (XZ)", &control.x, .01f))
                                            {
                                                auto candidate = link;
                                                candidate.control = control;
                                                if (candidate.valid())
                                                {
                                                    link = candidate;
                                                    chartChanged = true;
                                                }
                                            }
                                            if (ImGui::Button("Straighten"))
                                            {
                                                link.control = .5f * (link.channel.a + link.channel.b);
                                                chartChanged = true;
                                            }
                                            ImGui::TreePop();
                                        }
                                        ImGui::PopID();
                                    }
                                }
                                else
                                    chartChanged |= ImGui::Checkbox("Navigation channel", &channel.enabled);
                                if (channel.enabled)
                                {
                                    chartChanged |= ImGui::DragFloat2("Channel A (XZ)", &channel.a.x, .01f);
                                    chartChanged |= ImGui::DragFloat2("Channel B (XZ)", &channel.b.x, .01f);
                                    chartChanged |= ImGui::SliderFloat("Channel width", &channel.width, .2f, 10.f, "%.2f U",
                                                                      ImGuiSliderFlags_AlwaysClamp);
                                    channel.gap = std::clamp(channel.gap, 0.f, channel.width - .16f);
                                    chartChanged |= ImGui::SliderFloat("Separation zone", &channel.gap, 0.f,
                                                                       channel.width - .16f, "%.2f U", ImGuiSliderFlags_AlwaysClamp);
                                    if (!channel.valid())
                                        ImGui::TextDisabled("Invalid channel. Separate A and B by at least 0.4 U.");
                                    else
                                        ImGui::TextDisabled("A* guidance   %s   %s", channel.gap > 0.f ? "TSS" : "Fairway",
                                                            _radar.navigation.passage.label());
                                }
                                if (chartChanged)
                                {
                                    _traffic.junctions.reset();
                                    _radar.navigation.reset();
                                    _avoid.reset();
                                    for (auto& agent : _traffic.agents)
                                    {
                                        agent.navigation.reset();
                                        agent.avoid.reset();
                                    }
                                }
                                if (ImGui::Checkbox("Global pathfinding (A*)", &_radar.settings.pathfinding))
                                {
                                    _radar.navigation.reset();
                                    _avoid.reset();
                                }
                                if (_radar.settings.pathfinding)
                                {
                                    if (ImGui::Checkbox("Hybrid A* (turn radius and reverse)", &_radar.settings.hybrid))
                                    {
                                        _radar.navigation.reset();
                                        _avoid.reset();
                                    }
                                    const auto& nav = _radar.navigation;
                                    if (_radar.settings.hybrid)
                                        ImGui::TextDisabled("Radius %.3f U   Gear changes %u",
                                                            BoatHybridPath::turnRadius(_pilot.cruise), nav.hybrid.switches);
                                    ImGui::Checkbox("Show blocked cells", &_radar.settings.showGrid);
                                    ImGui::TextDisabled("Grid %d x %d   Plans %u   Expanded %u", nav.grid.size.x,
                                                        nav.grid.size.y, nav.plans, nav.expanded);
                                }
                                bool dockChanged = ImGui::Checkbox("Dock at final waypoint", &_radar.settings.dock);
                                if (_radar.settings.dock)
                                {
                                    dockChanged |= ImGui::SliderFloat("Berth heading", &_radar.settings.dockHeading,
                                                                      0.f, 360.f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
                                    ImGui::TextDisabled("Final leg uses Hybrid A*   P to release mooring");
                                }
                                if (dockChanged)
                                {
                                    _radar.navigation.reset();
                                    _avoid.reset();
                                    if (_pilot.mode == BoatAutopilot::Docked)
                                        releasePilot(BoatAutopilot::Manual);
                                }
                                if (ImGui::Checkbox("Avoid boats and shoals", &_avoid.enabled))
                                    _avoid.reset();
                                ImGui::SliderFloat("Cruise speed", &_pilot.cruise, .05f, 1.5f, "%.2f U/s",
                                                   ImGuiSliderFlags_AlwaysClamp);
                                auto& view = _boatCamera.settings;
                                ImGui::Combo("Boat camera", &view.mode, "Free\0Follow\0Chase\0");
                                ImGui::Combo("Boat HUD (H)", &hud.mode, "Auto\0Off\0On\0");
                                ImGui::TextDisabled("Shift+H: viewer   F3: stats");
                                if (hud.enabled(motion))
                                    _radar.controls();
                                if (motion.steering || view.mode != BoatCamera::Free || hud.enabled(motion))
                                {
                                    const int count = int(_buoyancy.bodies.size());
                                    if (count > 1)
                                    {
                                        int boat = motion.boat + 1;
                                        if (ImGui::SliderInt("Boat", &boat, 1, count, "%d", ImGuiSliderFlags_AlwaysClamp))
                                            motion.boat = boat - 1;
                                    }
                                }
                                if (view.mode != BoatCamera::Free)
                                {
                                    ImGui::SliderFloat("Camera distance", &view.distance, .3f, 3.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                                    ImGui::SliderFloat("Camera height", &view.height, .1f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                                    ImGui::SliderFloat("Camera response", &view.response, 1.f, 16.f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
                                    ImGui::SliderFloat("Orbit", &view.orbit, -180.f, 180.f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
                                    if (ImGui::Button("Centre view"))
                                        view.orbit = 0.f;
                                    ImGui::TextDisabled("Right mouse to orbit. Obstructed frames %u", _boatCamera.avoided);
                                }
                                if (motion.steering)
                                {
                                    const int count = int(_buoyancy.bodies.size());
                                    ImGui::TextDisabled("Arrows override throttle and rudder.");
                                    const auto lever = [&](const char* name, float& setting)
                                    {
                                        float input = setting;
                                        if (ImGui::SliderFloat(name, &input, -1.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
                                        {
                                            if (_pilot.active())
                                                releasePilot(BoatAutopilot::Manual);
                                            else if (_pilot.mode != BoatAutopilot::Off)
                                                _pilot.mode = BoatAutopilot::Manual;
                                            setting = input;
                                        }
                                    };
                                    lever("Throttle", motion.throttle);
                                    lever("Rudder", motion.rudder);
                                    ImGui::SliderFloat("Side drag", &motion.sideDrag, .1f, 20.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                                    ImGui::SliderFloat("Propeller wash", &hits.engine.strength, 0.f, 2.f, "%.2f",
                                                       ImGuiSliderFlags_AlwaysClamp);
                                    ImGui::SliderFloat("Engine spray", &hits.engine.spray, 0.f, 2.f, "%.2f",
                                                       ImGuiSliderFlags_AlwaysClamp);
                                    ImGui::TextDisabled("Propeller load %.2f   Active jets %u",
                                                        hits.engine.count ? hits.engine.packets[0].source.w : 0.f, hits.engine.count);
                                    if (ImGui::Button("Neutral"))
                                        releasePilot(BoatAutopilot::Manual);
                                    if (motion.boat < count)
                                    {
                                        const auto& boat = _buoyancy.bodies[motion.boat];
                                        ImGui::TextDisabled("Turn %.1f deg   Speed %.3f   Through water %.3f",
                                                            glm::degrees(boat.heading), length(boat.speed),
                                                            length(boat.speed - hits.current));
                                    }
                                }
                            }
                        }
                        ImGui::SliderFloat("Impact ripples", &hits.ripples, 0.f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Splash intensity", &hits.splashes, 0.f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::TextDisabled("Click the lake to splash. Active impacts %u / 8", hits.count);
                        ImGui::SliderFloat("Boat wakes", &hits.trail, 0.f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Bow waves", &hits.bow, 0.f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Wake foam", &hits.foam, 0.f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::TextDisabled("Active wakes %u / 3", hits.activeWakes);
                        ImGui::SliderFloat("Water caustics", &shading.waterLight.x, 0.f, 3.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Underwater scattering", &shading.waterLight.y, 0.f, 4.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::Combo("Underwater view", &shading.underwaterView, "Off\0Scene\0TIR mask\0");
                        ImGui::SliderFloat("Underwater IOR", &shading.underwaterIOR, 1.f, 1.6f, "%.3f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Waterline radius", &shading.waterlineRadius, 0.f, .12f, "%.3f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        auto& lens = _droplets.settings;
                        ImGui::SliderFloat("Water exit droplets", &lens.exitDrops, 0.f, 1.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Lens drainage", &lens.drainSeconds, .25f, 15.f, "%.2f s",
                                           ImGuiSliderFlags_AlwaysClamp);
                        if (_droplets.drain.age < 1.f)
                            ImGui::Text("Draining %.2f s", (1.f - _droplets.drain.age) * lens.drainSeconds);
                        ImGui::SliderFloat("Underwater light shafts", &shading.waterShafts, 0.f, 3.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Suspended particles", &shading.particleDensity, 0.f, 1.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Particle drift speed", &shading.particleSpeed, 0.f, 4.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::Text("Critical angle %.2f deg", glm::degrees(std::asin(1.f / shading.underwaterIOR)));
                        ImGui::Checkbox("Planar water reflections", &shading.planarWater);
                        const auto& targets = _scene.waterTargets;
                        if (shading.planarWater && (shading.waterOptics.x > 0.f || shading.waterOptics.y > 0.f))
                        {
                            ImGui::Combo("Underwater capture resolution", &shading.waterResolution,
                                         "Adaptive\0Half\0Quarter\0");
                            ImGui::Checkbox("Adaptive reflection updates", &shading.adaptiveWater);
                            if (shading.adaptiveWater)
                            {
                                ImGui::Checkbox("Stagger underwater captures", &shading.staggerWater);
                                ImGui::SliderInt("Animated mirror interval", &shading.reflectionInterval, 1, 16,
                                                 "%d frames", ImGuiSliderFlags_AlwaysClamp);
                                ImGui::SliderInt("Mirror reprojection frames", &shading.reflectionReprojection, 0, 3,
                                                 "%d", ImGuiSliderFlags_AlwaysClamp);
                            }
                            ImGui::Checkbox("GPU water captures", &shading.gpuWater);
                            if (shading.gpuWater)
                                ImGui::SliderFloat("Reflection LOD pixels", &shading.reflectionPixels, 0.f, 64.f,
                                                   "%.2f", ImGuiSliderFlags_AlwaysClamp);
                            using Action = InstancedScene::WaterTargets::Action;
                            const char* status = targets.action == Action::Capture ? "Updated" :
                                                 targets.action == Action::Reproject ? "Reprojected" :
                                                 targets.action == Action::Outside ? "Outside view" :
                                                 targets.action == Action::Occluded ? "Occluded" :
                                                 targets.action == Action::Reuse ? "Cached" : "Off";
                            ImGui::Text("%s   Age %u   Updates %u   Reused %u", status, targets.age,
                                        targets.captures, targets.reused);
                            ImGui::Text("Outside %u   Occluded %u   Reprojected %u", targets.outside,
                                        targets.occluded, targets.reprojections);
                            if (targets.planar)
                                ImGui::Text("Mirror %ux%u   %s   Draws %u", targets.planar->extent.width,
                                            targets.planar->extent.height, targets.gpu ? "GPU" : "CPU", targets.draws);
                            if (targets.gpu && targets.feedback)
                                ImGui::Text("Mirror LOD %u / %u / %u   Triangles %llu", targets.levels[0],
                                            targets.levels[1], targets.levels[2],
                                            static_cast<unsigned long long>(targets.triangles));
                            if (targets.bottomCaptures || targets.shore.captures)
                            {
                                const auto& shore = targets.shore;
                                ImGui::Text("Lake bed   Updates %u   Reused %u", targets.bottomCaptures, targets.bottomReused);
                                ImGui::Text("Shore   Updates %u   Reused %u   Age %u", shore.captures, shore.reused, shore.age);
                                if (targets.air)
                                    ImGui::Text("Shore %ux%u", targets.air->extent.width, targets.air->extent.height);
                                ImGui::Text("Estimated contribution   Bed %.1f%%   Shore %.1f%%",
                                            targets.contribution.x * 100.f, targets.contribution.y * 100.f);
                                ImGui::Text("Quarter captures   Bed %u   Shore %u", targets.reducedCaptures, shore.reducedCaptures);
                                const auto& pacing = targets.pacing;
                                ImGui::Text("Both %u   Bed only %u   Shore only %u   Neither %u",
                                            pacing.both, pacing.bottomOnly, pacing.shoreOnly, pacing.neither);
                                ImGui::Text("Shore updates advanced %u", pacing.advanced);
                                if (targets.shoreAction == Action::Capture || targets.shoreAction == Action::Reuse)
                                    ImGui::Text("Shore %s   %s   Draws %u", shore.gpu ? "GPU" : "CPU",
                                                targets.shoreAction == Action::Capture ? "Updated" : "Cached", shore.draws);
                                if (shore.gpu && shore.feedback)
                                    ImGui::Text("Shore LOD %u / %u / %u   Triangles %llu", shore.levels[0],
                                                shore.levels[1], shore.levels[2],
                                                static_cast<unsigned long long>(shore.triangles));
                            }
                        }
                        ImGui::SliderFloat("Water reflections", &shading.waterOptics.x, 0.f, 1.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Water refraction", &shading.waterOptics.y, 0.f, 1.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                    }
                    if (shading.climate.w > 0.f)
                    {
                        bool map = shading.climate.w == 2.f;
                        if (ImGui::Checkbox("Biome map", &map))
                            shading.climate.w = map ? 2.f : 1.f;
                        ImGui::SameLine();
                        ImGui::Text("Moisture %.2f   Scale %.2f", shading.climate.y, shading.climate.z);
                        if (map)
                            ImGui::TextUnformatted("Dry (ochre) / Meadow (lime) / Forest (teal) / Rock (grey)");
                    }
                    ImGui::Combo("Ground material", &shading.mode, shading.names.data(), int(shading.names.size()));
                    if (shading.mode != 0)
                    {
                        ImGui::SliderFloat("Tiles per unit", &shading.frequency, .25f, 6.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        if (shading.mode != 1)
                            ImGui::SliderFloat("Projection sharpness", &shading.sharpness, 1.f, 12.f, "%.1f",
                                               ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Ground normal strength", &shading.strength, 0.f, 2.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                    }
                    if (ImGui::TreeNode("Splat and detail maps"))
                    {
                        const auto& map = _terrain->splat;
                        if (!_terrain->splatFile.empty())
                            ImGui::Text("Splat %dx%d   R grass / G soil / B rock", map.width, map.height);
                        else
                            ImGui::TextDisabled("Automatic weights. Try --splatmap demo");
                        if (shading.mode == 0)
                            ImGui::TextDisabled("Baked shading ignores both maps");
                        if (shading.mode == 1 || shading.mode == 2)
                        {
                            ImGui::Text("Detail %dx%d", _terrain->detail.width, _terrain->detail.height);
                            ImGui::SliderFloat("Detail strength", &shading.detailStrength, 0.f, 2.f, "%.2f",
                                               ImGuiSliderFlags_AlwaysClamp);
                            ImGui::SliderFloat("Detail tiles per unit", &shading.detailFrequency, 1.f, 24.f, "%.1f",
                                               ImGuiSliderFlags_AlwaysClamp);
                            ImGui::SliderFloat("Detail fade end", &shading.detailDistance, .25f, 10.f, "%.2f",
                                               ImGuiSliderFlags_AlwaysClamp);
                        }
                        ImGui::TreePop();
                    }
                    ImGui::Checkbox("Terrain LOD view", &_scene.showGroundLod);
                    if (_scene.showGroundLod)
                        ImGui::TextDisabled("Green 0   Amber 1   Blue 2");
                }
                ImGui::BeginDisabled(!_scene.supportsGpuCulling());
                ImGui::Checkbox("GPU culling", &_scene.gpuCulling);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(!_scene.gpuCulling || !_scene.supportsBindless());
                ImGui::Checkbox("Bindless", &_scene.bindless);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(!_scene.gpuCulling || !_scene.bindless || !_scene.supportsHiZ());
                ImGui::Checkbox("Hi-Z", &_scene.hiZ);
                ImGui::SameLine();
                ImGui::BeginDisabled(!_scene.hiZ);
                ImGui::Checkbox("Temporal", &_scene.temporalHiZ);
                ImGui::EndDisabled();
                ImGui::EndDisabled();
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Draw previous survivors first, then recover newly visible objects using current depth.");
                if (stats.temporal && stats.feedback)
                    ImGui::Text("Early %u   late %u   skipped %u/%u", stats.early, stats.late,
                                stats.occluded, stats.depthInstances);
                else if (stats.hiZ && stats.feedback)
                    ImGui::Text("Hi-Z   occluded %u/%u   depth draws 1", stats.occluded, stats.depthInstances);
                else if (_scene.hiZ && !stats.hiZ)
                    ImGui::TextDisabled("Hi-Z needs bindless and frustum culling");
                if (stats.bindless)
                {
                    ImGui::Text("Indirect Count   %u maps", textureTable.size);
                    if (stats.temporal && stats.shadowFeedback)
                        ImGui::Text("Commands   early %u   late %u   shadow %u", stats.cameraCommands,
                                    stats.lateCommands, stats.shadowCommands);
                    else if (stats.shadowFeedback)
                        ImGui::Text("Commands   camera %u/%u   shadow %u/%u", stats.cameraCommands, stats.commands,
                                    stats.shadowCommands, stats.shadowCapacity());
                }
                else if (stats.indirect)
                    ImGui::Text("Fixed indirect   %u commands per view", stats.commands);
                else
                    ImGui::TextDisabled("CPU direct");
                if (stats.indirect)
                    ImGui::TextDisabled(stats.feedback ? "GPU visibility delayed by %u frame(s)" : "Waiting for GPU counters",
                                        frameCount());
                ImGui::BeginDisabled(!_scene.gpuCulling || !_scene.lodIndexCount);
                ImGui::Checkbox("GPU LOD", &_lod);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(145);
                ImGui::SliderFloat("Error (px)", &_lodPixels, .01f, 64.f, "%.2f",
                                   ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Higher pixel budgets allow coarser camera meshes. Transparent objects keep LOD0.");
                if (_lod)
                {
                    auto& transitions = _scene.transitions;
                    ImGui::Checkbox("Smooth LOD", &transitions.enabled);
                    if (transitions.enabled)
                    {
                        ImGui::SameLine();
                        if (_terrain)
                            ImGui::Text("Morph %u   Fading %u", stats.groundMorphs, stats.fading);
                        else
                            ImGui::Text("Fading %u", stats.fading);
                        float percent = transitions.hysteresis * 100.f;
                        if (ImGui::SliderFloat("Hysteresis", &percent, 0.f, 50.f, "%.0f%%", ImGuiSliderFlags_AlwaysClamp))
                            transitions.hysteresis = percent * .01f;
                        ImGui::SliderFloat(_terrain ? "Duration per LOD" : "Fade", &transitions.durationMs,
                                           0.f, 500.f, "%.0f ms",
                                           ImGuiSliderFlags_AlwaysClamp);
                    }
                }
                ImGui::EndDisabled();
                if (_lod && stats.cameraTolerance == 0)
                    ImGui::TextDisabled(_scene.lodIndexCount ? "LOD0 fallback" : "No simplified meshes");
                else if (_lod && stats.feedback)
                    ImGui::Text("LOD0 %u   LOD1 %u   LOD2 %u", _draws.levels[0], _draws.levels[1], _draws.levels[2]);
                filteringControls();
                if (_tiled || !_depthMap.empty())
                {
                    ImGui::SliderFloat("Parallax depth", &_renderer.parallaxDepth, 0.f, .1f, "%.4f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Material %zu in scene units. Zero keeps normal mapping only.", _depthMaterial);
                    ImGui::BeginDisabled(_renderer.parallaxDepth <= 0.f);
                    ImGui::SliderFloat("Parallax self-shadow", &_renderer.parallaxShadows, 0.f, 1.f, "%.2f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Trace towards the sun through the relief. Zero keeps POM without shadows.");
                    ImGui::EndDisabled();
                }
                int specular = int(_renderer.specularAA);
                if (ImGui::Combo("Specular AA", &specular, specularModes, IM_ARRAYSIZE(specularModes)))
                    _renderer.specularAA = SpecularAA(specular);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Classic uses normal derivatives. Filtered also averages four samples and "
                                      "accounts for normal detail lost in mipmaps.");
                ImGui::Checkbox("Soft shadows (PCSS)", &_pcss);
                if (_pcss)
                {
                    ImGui::SliderFloat("Sun radius", &_pcssRadius, .1f, 2.f, "%.2f deg", ImGuiSliderFlags_AlwaysClamp);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Angular radius. Larger values widen the penumbra away from contact.");
                }
                ImGui::Checkbox("Cascaded shadows", &_csm);
                if (_csm)
                {
                    ImGui::SameLine();
                    ImGui::Checkbox("Show splits", &_csmView);
                    ImGui::Text("Near %.2f   mid %.2f   far scene", cascadeEnds[0], cascadeEnds[1]);
                    ImGui::Text("Map updates   %zu / %zu / %zu", _updates[1], _updates[2], _updates[0]);
                    if (stats.tileCount == 3 && (!stats.indirect || stats.shadowFeedback))
                        ImGui::TextDisabled("Triangles   %u / %u / %u", stats.tiles[1].triangles,
                                            stats.tiles[2].triangles, stats.tiles[0].triangles);
                }
                ImGui::Checkbox("Shadow cache", &_scene.cacheShadows);
                if (_scene.cacheShadows)
                {
                    ImGui::SameLine();
                    const char* mode = stats.shadowReused ? "Reuse" : stats.staticReused ? "Restore" : "Render";
                    ImGui::Text("%s  hits %zu  builds %zu", mode, _cacheHits, _cacheBuilds);
                    ImGui::Checkbox("Split casters", &_scene.splitShadows);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Cache static depth. Try 3 x 3 grid with Spin Y, or mark a dynamic node.");
                    if (_scene.splitShadows)
                    {
                        ImGui::SameLine();
                        ImGui::Text("Static %u   dynamic %u", stats.staticCasters, stats.dynamicCasters);
                    }
                }
                ImGui::BeginDisabled(!_scene.gpuCulling || !_scene.lodIndexCount);
                ImGui::Checkbox("Shadow LOD", &_shadowLod);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(130);
                ImGui::SliderFloat("Error (texels)", &_shadowTexels, .01f, 64.f, "%.2f",
                                   ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Shadow map tolerance independent of camera position and LOD transitions.");
                ImGui::EndDisabled();
                if (_shadowLod && stats.shadowLimit == 0)
                    ImGui::TextDisabled("Shadow LOD0 fallback");
                else if (_shadowLod && stats.shadowFeedback && !stats.shadowReused)
                    ImGui::Text("Sun   LOD0 %u   LOD1 %u   LOD2 %u", stats.shadowLevels[0],
                                stats.shadowLevels[1], stats.shadowLevels[2]);
                ImGui::Text("Camera   draws %u   visible %u", _draws.draws, stats.visible);
                if (stats.indirect && !stats.shadowFeedback)
                    ImGui::TextDisabled("Shadow   draws %u   waiting for counters", stats.shadowDraws);
                else
                {
                    ImGui::Text("Shadow   draws %u   casters %u", stats.shadowDraws, stats.shadowCasters);
                    ImGui::TextDisabled("Triangles   camera %u   shadow %u", _draws.triangles, stats.shadowTriangles);
                }
                ImGui::TextDisabled("%zu nodes updated", stats.changedNodes);
                if (!_window)
                {
                    changed = ImGui::Checkbox("3 x 3 grid", &_grid);
                    ImGui::SameLine();
                }
                ImGui::Text("F9 Instancing %s", _stats.queue.autoInstance ? "on" : "off");
                if (!_window && !changed && ImGui::CollapsingHeader("Scene graph", _room ? 0 : ImGuiTreeNodeFlags_DefaultOpen))
                    nodeEditor();
                ImGui::Separator();
                const auto fits = [&](bool ssr, bool ao, bool contacts, bool forceMotion = false, bool forceGI = false)
                {
                    const bool gi = _ssgi || forceGI;
                    const bool motion = forceMotion || _blur.settings.shutter.enabled || _taa || (ssr && _reflections.usesMotion()) ||
                                        (ao && _ao.temporal) || (gi && _gi.temporal);
                    return SceneRenderer::cameraAttachments(ssr, ao, contacts, motion, gi) <= _attachmentLimit;
                };
                if (ImGui::TreeNode("Wind and foliage"))
                {
                    if (_terrain && _terrain->grove)
                    {
                        const auto& grove = *_terrain->grove;
                        const auto& trees = stats.groveLevels[0];
                        const auto& bushes = stats.groveLevels[1];
                        ImGui::Text("Grove seed %u   %s", grove.seed, stats.indirect ? "GPU" : "CPU");
                        const uint32_t patches = _window ? uint32_t(_window->pages.size()) : 1;
                        ImGui::Text("Trees %u/%u    visible LOD %u / %u / %u",
                                    _window ? _window->trees : grove.trees.planted, patches * grove.trees.limit, trees[0], trees[1], trees[2]);
                        ImGui::Text("Bushes %u/%u   visible LOD %u / %u / %u",
                                    _window ? _window->bushes : grove.bushes.planted, patches * grove.bushes.limit, bushes[0], bushes[1], bushes[2]);
                        if (_scene.impostorPixels > 0.f)
                        {
                            ImGui::Text("LOD 2 impostors   %u visible", trees[2] + bushes[2]);
                            ImGui::SliderFloat("Impostor size (px)", &_scene.impostorPixels, 1.f, 512.f, "%.0f",
                                               ImGuiSliderFlags_AlwaysClamp);
                            if (!stats.indirect || !stats.cameraTolerance)
                                ImGui::TextDisabled("Enable GPU culling and camera LOD to use impostors.");
                        }
                    }
                    if (_grass)
                    {
                        auto& g = _scene.grass;
                        const auto& levels = stats.grassLevels;
                        ImGui::Text("%s grass   %u x %u per patch   LOD %u / %u / %u",
                                    stats.indirect ? "GPU" : "CPU", g.columns, g.rows, levels[0], levels[1], levels[2]);
                        ImGui::SliderFloat("Blade height", &g.height, .25f, 2.f, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
                        if (g.terrain)
                        {
                            ImGui::TextDisabled("Grid before slope and ground cover filtering");
                            ImGui::SliderFloat("Max grass slope", &g.maxSlope, 0.f, 80.f, "%.1f deg",
                                               ImGuiSliderFlags_AlwaysClamp);
                        }
                        int seed = int(g.seed);
                        if (ImGui::SliderInt("Grass seed", &seed, 0, 65535, "%d", ImGuiSliderFlags_AlwaysClamp))
                            g.seed = uint32_t(seed);
                        ImGui::TextDisabled("Grass follows the active wind field.");
                    }
                    auto& wind = _scene.wind;
                    ImGui::SliderInt("Wind material", &wind.material, -1, int(_scene.materials.size()) - 1,
                                     "%d", ImGuiSliderFlags_AlwaysClamp);
                    if (wind.material < 0)
                        ImGui::TextDisabled("Select a material or start 84 --wind for the gallery plants.");
                    ImGui::SliderFloat("Wind strength", &wind.strength, 0.f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Wind speed", &_windSpeed, 0.f, 4.f, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Wind azimuth", &wind.azimuth, -180.f, 180.f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
                    if (_grass || _panels.foliage || _foliageMaterial >= 0 || (_terrain && _terrain->grove))
                    {
                        ImGui::Separator();
                        if (_panels.foliage)
                            ImGui::TextDisabled("Procedural leaves   %zu", *_panels.foliage);
                        if (_foliageMaterial >= 0)
                            ImGui::TextDisabled("Imported leaves   %d", _foliageMaterial);
                        auto& leaf = _renderer.leaves;
                        ImGui::SliderFloat("Leaf transmission", &leaf.transmission, 0.f, 1.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Optical thickness", &leaf.thickness, .1f, 4.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                    }
                    else
                        ImGui::TextDisabled("Use --foliage or --foliage-material N for two-sided lighting.");
                    ImGui::TreePop();
                }
                if (ImGui::TreeNode("Rain and wet surfaces"))
                {
                    auto& w = _renderer.weather;
                    if (ImGui::Button("Dry"))
                        w.wetness = w.rain = 0.f;
                    ImGui::SameLine();
                    if (ImGui::Button("Wet"))
                    {
                        w.wetness = 1.f;
                        w.rain = 0.f;
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Rain"))
                        w.wetness = w.rain = 1.f;
                    ImGui::SliderFloat("Wetness", &w.wetness, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Rain intensity", &w.rain, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    auto& drops = _droplets.settings;
                    ImGui::Checkbox("Rain droplets", &drops.enabled);
                    if (drops.enabled)
                    {
                        ImGui::SliderFloat("Drop density", &drops.density, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Refraction", &drops.refraction, 0.f, 2.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                        if (w.rain == 0.f)
                            ImGui::TextDisabled("Rain droplets require rainfall.");
                    }
                    if (_room && !_openRoof)
                        ImGui::TextDisabled("The ceiling shelters the floor. Try --open-roof.");
                    ImGui::TreePop();
                }
                ImGui::Checkbox("Volumetric lighting", &_volumetrics);
                if (_volumetrics && ImGui::TreeNode("Volume settings"))
                {
                    ImGui::SliderFloat("Fog density", &_volume.density, 0.f, 1.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Fog range", &_volume.range, .25f, 40.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Height falloff", &_volume.falloff, 0.f, 4.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Anisotropy", &_volume.anisotropy, -.8f, .85f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Local scattering", &_volume.localStrength, 0.f, 4.f, "%.2f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    if (_scene.packedLights[0].w <= 0.f)
                        ImGui::TextDisabled("Enable a preset under Local lights to illuminate the fog");
                    ImGui::Checkbox("Volume shadows", &_volume.shadows);
                    ImGui::Checkbox("God rays", &_volume.godRays);
                    if (_volume.godRays)
                    {
                        ImGui::SliderFloat("Shaft strength", &_volume.shaftStrength, 0.f, 2.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        if (_ibl && _environment.cloudy() && _environment.clouds.shadows &&
                            _volume.projectClouds(sunDirection()))
                            ImGui::TextDisabled("Cloud shadow map   512 x 512   builds %u", _environment.clouds.shadowBuilds);
                    }
                    int view = int(_volume.view);
                    if (ImGui::Combo("Volume view", &view, "Scene\0In-scattering\0Transmittance\0Sun visibility\0Local scattering\0"))
                    {
                        _volume.view = VolumeView(view);
                        if (_volume.debug())
                            _ao.show = _contact.show = _gi.show = false;
                    }
                    ImGui::TreePop();
                }
                ImGui::BeginDisabled(!_contacts && !fits(_ssr, _gtao, true));
                ImGui::Checkbox("Contact shadows", &_contacts);
                ImGui::EndDisabled();
                if (_contacts && ImGui::TreeNode("Contact shadow settings"))
                {
                    ImGui::SliderFloat("Ray length", &_contact.length, .01f, 1.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Ray thickness", &_contact.thickness, .005f, .25f, "%.3f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Contact strength", &_contact.strength, 0.f, 1.f, "%.2f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    if (ImGui::Checkbox("Show contact shadows", &_contact.show) && _contact.show)
                    {
                        _ao.show = _gi.show = false;
                        _volume.view = VolumeView::Scene;
                    }
                    ImGui::TreePop();
                }
                ImGui::BeginDisabled(!_gtao && !fits(_ssr, true, _contacts));
                ImGui::Checkbox("Ground truth ambient occlusion", &_gtao);
                ImGui::EndDisabled();
                if (_gtao && ImGui::TreeNode("GTAO settings"))
                {
                    ImGui::SliderFloat("AO radius", &_ao.radius, .02f, 3.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("AO strength", &_ao.strength, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    if (ImGui::Checkbox("Show GTAO", &_ao.show) && _ao.show)
                    {
                        _contact.show = _gi.show = false;
                        _volume.view = VolumeView::Scene;
                    }
                    ImGui::BeginDisabled(!_ao.temporal && !fits(_ssr, true, _contacts, true));
                    ImGui::Checkbox("Temporal GTAO", &_ao.temporal);
                    ImGui::EndDisabled();
                    if (_ao.temporal)
                    {
                        ImGui::SliderFloat("AO history weight", &_ao.historyWeight, 0.f, .98f, "%.3f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        if (ImGui::Button("Reset GTAO history"))
                            _ao.resetHistory();
                        ImGui::SameLine();
                        ImGui::TextDisabled("%llu frames", static_cast<unsigned long long>(_ao.targets.frames));
                    }
                    ImGui::TreePop();
                }
                ImGui::BeginDisabled(!_ssgi && !fits(_ssr, _gtao, _contacts, false, true));
                ImGui::Checkbox("Screen space global illumination", &_ssgi);
                ImGui::EndDisabled();
                if (_ssgi && ImGui::TreeNode("SSGI settings"))
                {
                    ImGui::SliderFloat("GI radius", &_gi.radius, .05f, 6.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("GI strength", &_gi.strength, 0.f, 4.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    if (ImGui::Checkbox("Show SSGI", &_gi.show) && _gi.show)
                    {
                        _ao.show = _contact.show = false;
                        _volume.view = VolumeView::Scene;
                    }
                    ImGui::BeginDisabled(!_gi.temporal && !fits(_ssr, _gtao, _contacts, true));
                    ImGui::Checkbox("Temporal SSGI", &_gi.temporal);
                    ImGui::EndDisabled();
                    if (_gi.temporal)
                    {
                        ImGui::SliderFloat("GI history weight", &_gi.historyWeight, 0.f, .98f, "%.3f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        if (ImGui::Button("Reset SSGI history"))
                            _gi.resetHistory();
                        ImGui::SameLine();
                        ImGui::TextDisabled("%llu frames", static_cast<unsigned long long>(_gi.targets.frames));
                    }
                    ImGui::TreePop();
                }
                ImGui::BeginDisabled(maskView() || (!_taa && !fits(_ssr, _gtao, _contacts, true)));
                if (ImGui::Checkbox("Temporal anti-aliasing", &_taa) && !_taa && _drs.enabled)
                {
                    _drs.enabled = false;
                    targetsDirty = true;
                }
                ImGui::EndDisabled();
                if (_taa)
                {
                    resolutionControls();
                    ImGui::SliderFloat("TAA history weight", &_antialiasing.historyWeight, 0.f, .98f, "%.2f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("TAA anti-ghosting", &_antialiasing.antiGhosting, 0.f, 1.f, "%.2f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    ImGui::Checkbox("Temporal stability", &_antialiasing.stability);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Use velocity history and adapt to raster changes. Strength follows anti-ghosting.");
                    ImGui::SliderFloat("TAA sharpening", &_taaSharpness, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::Checkbox("Show TAA weights", &_taaWeights);
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Black: current frame only. Brighter: more history.");
                    if (ImGui::Button("Reset TAA history"))
                        _antialiasing.resetHistory();
                    ImGui::SameLine();
                    if (_antialiasing.targets.frames)
                        ImGui::TextDisabled("%llu frames", static_cast<unsigned long long>(_antialiasing.targets.frames));
                    else
                        ImGui::TextDisabled("Waiting for scene color");
                }
                ImGui::BeginDisabled(!_canIBL);
                ImGui::Checkbox("Image-based lighting", &_ibl);
                if (_ibl)
                {
                    ImGui::Checkbox("Physical sky", &_environment.physicalSky);
                    if (_environment.physicalSky)
                    {
                        ImGui::Checkbox("Night lighting", &_environment.night);
                        auto& clouds = _environment.clouds;
                        ImGui::Checkbox("Dynamic clouds", &clouds.enabled);
                        if (clouds.enabled)
                        {
                            ImGui::SliderFloat("Cloud cover", &clouds.coverage, 0.f, 1.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
                            ImGui::SliderFloat("Cloud density", &clouds.density, .001f, .08f, "%.4f", ImGuiSliderFlags_AlwaysClamp);
                            ImGui::SliderFloat("Wind speed", &_cloudSpeed, 0.f, 120.f, "%.1f m/s", ImGuiSliderFlags_AlwaysClamp);
                            ImGui::Checkbox("Cloud shadows", &clouds.shadows);
                        }
                    }
                    const auto source = _environment.physicalSky ? (_environment.night ? "Moonlight" : "Rayleigh + Mie") :
                                        _environment.panorama ? "Radiance HDR" : "Studio";
                    ImGui::TextDisabled("%s   bakes %u", source, _bakes);
                    ImGui::SliderFloat("IBL intensity", &_environment.intensity, .01f, 4.f, "%.2f",
                                       ImGuiSliderFlags_AlwaysClamp);
                    if (!_environment.physicalSky)
                        ImGui::SliderFloat("IBL yaw", &_yaw, -180.f, 180.f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
                    probeControls();
                    ImGui::BeginDisabled(!_canSSR || maskView() || (!_ssr && !fits(true, _gtao, _contacts)));
                    ImGui::Checkbox("Screen space reflections", &_ssr);
                    if (_ssr && ImGui::TreeNode("SSR settings"))
                    {
                        ImGui::SliderFloat("Ray distance", &_reflections.maxDistance, .1f, 10.f, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SliderFloat("Thickness", &_reflections.thickness, .002f, .1f, "%.3f",
                                           ImGuiSliderFlags_AlwaysClamp);
                        int filter = int(_reflections.filter);
                        if (ImGui::Combo("Denoising", &filter, "Off\0Spatial\0Temporal + spatial\0"))
                        {
                            _reflections.filter = SSRFilter(filter);
                            if (!fits(true, _gtao, _contacts, true))
                                _reflections.motionVectors = false;
                            _reflections.resetHistory();
                        }
                        if (_reflections.filter != SSRFilter::None)
                            ImGui::SliderFloat("Spatial strength", &_reflections.spatialStrength, 0.f, 2.f, "%.2f",
                                               ImGuiSliderFlags_AlwaysClamp);
                        if (_reflections.filter == SSRFilter::Temporal)
                        {
                            ImGui::BeginDisabled(!fits(true, _gtao, _contacts, true));
                            ImGui::Checkbox("Motion vectors", &_reflections.motionVectors);
                            if (_reflections.motionVectors)
                            {
                                ImGui::Checkbox("Show motion", &_reflections.showMotion);
                                if (_reflections.showMotion)
                                    ImGui::SliderFloat("Full speed (px)", &_reflections.motionScale, .5f, 64.f, "%.1f",
                                                       ImGuiSliderFlags_AlwaysClamp);
                            }
                            ImGui::EndDisabled();
                            ImGui::SliderFloat("History weight", &_reflections.historyWeight, 0.f, .95f, "%.2f",
                                               ImGuiSliderFlags_AlwaysClamp);
                            if (ImGui::Button("Reset SSR history"))
                                _reflections.resetHistory();
                            ImGui::SameLine();
                            ImGui::TextDisabled("%llu frames", static_cast<unsigned long long>(_reflections.targets.frames));
                        }
                        ImGui::BeginDisabled(_reflections.usesMotion() && _reflections.showMotion);
                        ImGui::Checkbox("Show confidence", &_reflections.showConfidence);
                        ImGui::EndDisabled();
                        ImGui::TreePop();
                    }
                    ImGui::EndDisabled();
                    ImGui::Checkbox("Environment sky", &_showSky);
                    if (_showSky && _environment.physicalSky)
                        ImGui::Checkbox(_environment.night ? "Lunar disc" : "Solar disc", &_showSun);
                    else if (_showSky)
                        ImGui::SliderFloat("Sky blur", &_skyBlur, 0.f, 1.f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
                }
                ImGui::EndDisabled();
                emissionControls();
                localLightControls();
                const bool lunar = _ibl && _environment.physicalSky && _environment.night;
                ImGui::SliderFloat(lunar ? "Moon azimuth" : "Sun azimuth", &_azimuth, -180.f, 180.f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
                float elevation = degrees(std::atan(_elevation));
                if (ImGui::SliderFloat(lunar ? "Moon elevation" : "Sun elevation", &elevation, 0.f, 89.f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp))
                    _elevation = std::tan(radians(elevation));
                auto& meter = _meter.settings;
                ImGui::BeginDisabled(!_canMeter);
                ImGui::Checkbox("Auto exposure", &meter.automatic);
                ImGui::EndDisabled();
                if (meter.automatic)
                {
                    if (!sceneView() || focusView() || blurView())
                        ImGui::TextDisabled("Meter paused in diagnostic views");
                    else if (_meter.reading)
                    {
                        const auto value = *_meter.reading;
                        ImGui::Text("Exposure %.2fx   EV %+.2f   Target %+.2f", value.x, value.y, value.z);
                        ImGui::TextDisabled("Mean log2 luminance %.2f", value.w);
                    }
                    ImGui::SliderFloat("Exposure compensation", &meter.compensation, -3.f, 3.f, "%+.2f EV",
                                       ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Adapt to dark", &meter.darkRate, .1f, 10.f, "%.2f /s", ImGuiSliderFlags_AlwaysClamp);
                    ImGui::SliderFloat("Adapt to bright", &meter.brightRate, .1f, 10.f, "%.2f /s", ImGuiSliderFlags_AlwaysClamp);
                    if (ImGui::Button("Reset adaptation"))
                        _meter.reset();
                }
                else
                    ImGui::SliderFloat("Exposure", &_exposure, .2f, 3.f);
                auto& dof = _dof.settings;
                ImGui::Checkbox("Depth of field", &dof.enabled);
                if (dof.enabled && ImGui::TreeNode("Focus and bokeh"))
                {
                    if (!sceneView())
                        ImGui::TextDisabled("Depth of field paused in diagnostic views");
                    if (ImGui::Checkbox("Follow subject", &dof.follow) && !dof.follow)
                        dof.distance = _dof.focus;
                    if (dof.follow)
                        ImGui::TextDisabled("Focus %.2f scene units", _dof.focus);
                    else
                        ImGui::SliderFloat("Focus distance", &dof.distance, .1f, cameraFar, "%.2f",
                                           ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic);
                    dof.lensControls();
                    if (ImGui::Button("Reset focus"))
                    {
                        dof = SceneRenderer::DepthOfField::defaults;
                        dof.enabled = true;
                    }
                    ImGui::TreePop();
                }
                auto& blur = _blur.settings;
                ImGui::BeginDisabled(!blur.shutter.enabled && !fits(_ssr, _gtao, _contacts, true));
                blur.shutter.controls("Motion blur");
                ImGui::EndDisabled();
                if (blur.shutter.enabled)
                {
                    int mode = int(blur.view);
                    if (ImGui::Combo("Blur view", &mode, "Scene\0Velocity\0TileMax 8x8\0NeighborMax 4x4\0"))
                        blur.view = SceneRenderer::MotionBlur::View(mode);
                    if (!sceneView() || focusView())
                        ImGui::TextDisabled("Motion blur paused in diagnostic view");
                }
                auto& bloom = _bloom.settings;
                ImGui::Checkbox("HDR bloom", &bloom.enabled);
                if (bloom.enabled && ImGui::TreeNode("Bloom settings"))
                {
                    constexpr auto clamp = ImGuiSliderFlags_AlwaysClamp;
                    if (!sceneView() || focusView() || blurView())
                        ImGui::TextDisabled("Bloom paused in diagnostic views");
                    ImGui::SliderFloat("Bloom strength", &bloom.strength, 0.f, .5f, "%.3f", clamp);
                    ImGui::SliderFloat("Threshold", &bloom.threshold, 0.f, 8.f, "%.2f", clamp);
                    ImGui::SliderFloat("Soft knee", &bloom.knee, 0.f, 1.f, "%.2f", clamp);
                    ImGui::SliderFloat("Bloom radius", &bloom.radius, .5f, 2.f, "%.2f", clamp);
                    ImGui::Checkbox("Lens effects", &bloom.lens);
                    if (bloom.lens)
                    {
                        ImGui::SliderFloat("Lens streaks", &bloom.streaks, 0.f, .5f, "%.3f", clamp);
                        ImGui::SliderFloat("Ghosts and halo", &bloom.ghosts, 0.f, .25f, "%.3f", clamp);
                    }
                    ImGui::Checkbox("Show bloom only", &bloom.preview);
                    ImGui::TreePop();
                }
                ImGui::BeginDisabled(!_canGrade);
                _grade.controls("Color grading");
                ImGui::EndDisabled();
                if (_grade.enabled && (!sceneView() || focusView() || blurView() || (bloom.enabled && bloom.preview)))
                    ImGui::TextDisabled("Color grading paused in diagnostic views");
                if (ImGui::Button("Reset camera"))
                {
                    _reflections.resetHistory();
                    _antialiasing.resetHistory();
                    _ao.resetHistory();
                    _gi.resetHistory();
                    _blur.resetHistory();
                    _boatCamera.settings.mode = BoatCamera::Free;
                    _camera = initialCamera();
                    _meter.reset();
                    _scene.resetHistory();
                }
                if (_boatCamera.active == BoatCamera::Free)
                    ImGui::TextDisabled("WASD + right mouse button");
            }
            if (!hud.hideViewer)
                ImGui::End();
            const auto size = cameraExtent();
            if (!_drs.enabled && (size.width != color->extent.width || size.height != color->extent.height))
                targetsDirty = true;
            if (changed)
                EX_TRY(layoutGrid());
            // A switch from Free in the GUI must defer recording on this frame too.
            if (!_cameraRecorder.playing() && (_boatCamera.active != BoatCamera::Free ||
                (_buoyancy.settings.enabled && _boatCamera.settings.mode != BoatCamera::Free)))
                _lessonCamera = nullptr;
            return {};
        }

        Camera initialCamera() const
        {
            if (_terrain && _terrain->streaming)
            {
                const auto water = _terrain->shading.water;
                float altitude = .8f * _terrain->height + .56f;
                if (water.y > 0.f)
                    altitude = std::max(altitude, water.x + .56f);
                return {{.16f, altitude, 1.65f}, {0, 1, 0}, -94.f, -16.f, 2.f, .12f};
            }
            if (_terrain && !_grid)
                return {{.16f, .74f * _terrain->height + .25f, 2.52f}, {0, 1, 0}, -94.f, -22.f, 2.f, .12f};
            if (_grass && !_grid && width() >= height())
                return {{0, -.44f, 2.38f}, {0, 1, 0}, -90.f, -12.f, 2.f, .12f};
            if (_tiled && !_grid && width() >= height())
                return {{-.88f, -.39f, 1.58f}, {0, 1, 0}, -73.f, -17.f, 2.f, .12f};
            if (_room && !_grid && width() >= height())
                return {{-.47f, .15f, 2.67f}, {0, 1, 0}, -80.f, -4.f, 2.f, .12f};

            // Fit the near side of the bounding box, including tall objects and portrait windows.
            const float aspect = float(width()) / height();
            const auto halfHeight = std::max(_extents.y, _extents.x / aspect);
            const auto distance = _extents.z + 1.08f * halfHeight / std::tan(radians(verticalFov * .5f));
            return {{0, 0, std::max(4.65f, distance)}, {0, 1, 0}, -90.f, 0.f, 2.f, .12f};
        }

        bool _grid{}, _spin{}, _cpuCulling{}, _noBindless{}, _requestHiZ{}, _requestTemporal{}, _reported{}, _reportedLate{};
        bool _lod{}, _requestSmooth{}, _shadowLod{}, _reportedFade{}, _reportedMorph{};
        bool _requestCache{}, _requestSplit{}, _lastHit{};
        bool _csm{}, _csmView{}, _pcss{};
        float _pcssRadius{};
        static constexpr std::array cascadeEnds{.9f, 2.1f};
        std::array<size_t, 3> _updates{};
        uint32_t _lastRebuild = ~0u;
        std::optional<size_t> _spinning;
        size_t _cacheHits{}, _cacheBuilds{};
        float _lodPixels{}, _shadowTexels{};
        fs::path _file, _panorama, _depthMap;
        size_t _depthMaterial{};
        bool _tiled{}, _openRoof{}, _plants{};
        int _foliageMaterial = -1;
        std::optional<GrassPatch> _grass;
        std::optional<Terrain> _terrain;
        Buoyancy _buoyancy;
        BoatCamera _boatCamera;
        BoatDashboard _dashboard;
        BoatRadar _radar;
        BoatTraffic _traffic;
        BoatNavigationDebug _navigationDebug;
        BoatAutopilot _pilot;
        BoatAvoidance _avoid;
        float _trackedFocus{};
        InstancedScene::WaterInteraction _initialInteraction;
        InstancedScene::Wind _initialWind;
        float _windSpeed{};
        SceneRenderer::Environment _environment;
        SceneRenderer::Exposure _meter;
        SceneRenderer::MotionBlur _blur;
        SceneRenderer::RainDroplets _droplets;
        SceneRenderer::Bloom _bloom;
        SceneRenderer::DepthOfField _dof;
        Bistro::ColorGrading _grade;
        Texture* _gradeLut{};
        bool _canGrade{};
        Inputs _displayInputs;
        Push _displayPush;
        bool _canMeter{}, _traceExposure{};
        SceneRenderer::ScreenReflections _reflections;
        SceneRenderer::AmbientOcclusion _ao;
        SceneRenderer::GlobalIllumination _gi;
        SceneRenderer::VolumetricLighting _volume;
        bool _volumetrics{};
        SceneRenderer::ContactShadows _contact;
        unsigned _attachmentLimit{};
        bool _gtao{}, _ssgi{}, _contacts{};
        SceneRenderer::TemporalAA _antialiasing;
        bool _ssr{}, _canSSR{}, _canMotion{}, _taa{}, _taaWeights{};
        uint32_t _tsrScale = 100;
        float _taaSharpness{};
        bool _ibl{}, _showSky{}, _showSun{}, _canIBL{}, _room{};
        int _probeIndex{};
        float _yaw{}, _skyBlur = .22f, _cloudSpeed{};
        uint32_t _bakes{};
        mat4 _skyRay{1};
        unsigned _requestedAF{};
        VkExtent2D _filterRaster{};
        SceneRenderer _renderer;
        LightPreset _lightPreset{};
        RoomMaterials _panels;
        bool _linkPanels{};
        InstancedScene::Emission _initialEmission;
        float _lightIntensity{}, _shadowStrength{};
        std::optional<bool> _localHit;
        int _selectedLight{};
        InstancedScene _scene;
        std::vector<Edit> _edits;
        SceneDrawStats _draws;
        Texture* _shadow{}, *_atlas{};
        size_t _treeSize{}, _objectCount{}, _images{}, _selected{};
        static constexpr float verticalFov = 42.f, cameraFar = 100.f;
        vec3 _extents{};
        Camera _camera;
        float _azimuth = 125.f, _elevation = .72f, _exposure = 1.f;
    };
} // namespace Eugenix::Vulkan::Tutorial

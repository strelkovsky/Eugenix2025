#include "ViewerArguments.h"
#include "../GltfViewerOptions.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <iostream>

namespace Eugenix::Vulkan::Runner
{
    using namespace Tutorial;

    std::shared_ptr<GltfViewerOptions> makeViewerOptions()
    {
        return std::make_shared<GltfViewerOptions>();
    }

    Argument viewerFlag(GltfViewerOptions& viewer, std::string_view id, std::string_view key)
    {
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
            if (id != "84")
            {
                std::cerr << "Use " << key << " with sample 84.\n";
                return Argument::Invalid;
            }
            viewer.exposure.automatic |= key == "--auto-exposure" || key == "--exposure-trace";
            viewer.traceExposure |= key == "--exposure-trace";
            viewer.traceResolution |= key == "--drs-trace";
            auto& dof = viewer.dof;
            viewer.blur.shutter.enabled |= key == "--motion-blur";
            dof.enabled |= key == "--dof" || key == "--dof-view" || key == "--bokeh-hex";
            dof.visualize |= key == "--dof-view";
            dof.hexagonal |= key == "--bokeh-hex";
            auto& bloom = viewer.bloom;
            bloom.enabled |= key == "--bloom" || key == "--lens-effects" || key == "--bloom-view";
            bloom.lens |= key == "--lens-effects";
            bloom.preview |= key == "--bloom-view";
            viewer.clouds |= key == "--clouds" || key == "--cloud-no-shadows";
            viewer.noCloudShadows |= key == "--cloud-no-shadows";
            viewer.night |= key == "--night";
            viewer.linkPanels |= key == "--link-panels";
            viewer.physicalSky |= key == "--physical-sky" || key == "--sky-no-disc" ||
                                  viewer.clouds || viewer.night;
            viewer.hideSun |= key == "--sky-no-disc";
            viewer.ibl |= key == "--ibl" || key == "--ibl-no-sky";
            viewer.hideSky |= key == "--ibl-no-sky";
            viewer.probeRoom |= key == "--probe-room";
            viewer.openRoof |= key == "--open-roof";
            viewer.wet |= key == "--wet";
            if (key == "--terrain" || key == "--terrain-lod-view" || key == "--terrain-stream" ||
                key == "--terrain-horizon")
            {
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
                viewer.enableTraffic();
            if (key == "--water" || key == "--water-reflection-cpu" ||
                key == "--buoyancy" || key == "--boat-collisions" || key == "--boat-autopilot")
            {
                viewer.enableWater();
                auto& motion = viewer.buoyancy;
                viewer.autopilot |= key == "--boat-autopilot";
                motion.enabled |= key == "--buoyancy" || key == "--boat-collisions" || key == "--boat-autopilot";
                motion.collisions |= key == "--boat-collisions";
                if (key == "--water-reflection-cpu")
                    viewer.terrain->shading.gpuWater = false;
            }
            if (key == "--forest" || key == "--biomes" || key == "--biome-view")
                viewer.enableForest(key != "--forest", key == "--biome-view");
            if (key == "--impostors")
            {
                auto& grove = viewer.enableGrove();
                if (grove.impostorPixels == 0.f)
                    grove.impostorPixels = 128.f;
            }
            if (key == "--grove")
                viewer.enableGrove();
            if (key == "--grass" && !viewer.grass)
                viewer.grass.emplace();
            viewer.foliage |= key == "--foliage";
            viewer.wind |= key == "--wind";
            viewer.rain |= key == "--rain";
            viewer.droplets.enabled |= key == "--droplets";
            viewer.ssr |= key == "--ssr";
            viewer.ssrView |= key == "--ssr-view";
            using SSRFilter = decltype(viewer.ssrFilter);
            if (key == "--ssr-spatial")
                viewer.ssrFilter = SSRFilter::Spatial;
            if (key == "--ssr-temporal" || key == "--ssr-camera-only" || key == "--motion-view")
                viewer.ssrFilter = SSRFilter::Temporal;
            viewer.cameraOnly |= key == "--ssr-camera-only";
            viewer.motionView |= key == "--motion-view";
            viewer.volume.godRays |= key == "--god-rays";
            viewer.volumetrics |= key == "--volumetrics" || key == "--volume-no-shadows" || key == "--god-rays";
            if (key == "--volume-no-shadows")
                viewer.volume.shadows = false;
            viewer.contacts |= key == "--contact-shadows" || key == "--contact-view";
            viewer.contactView |= key == "--contact-view";
            viewer.gtao |= key == "--gtao" || key == "--gtao-view" || key == "--gtao-spatial";
            viewer.ssgi |= key == "--ssgi" || key == "--ssgi-view" || key == "--ssgi-spatial";
            viewer.gtaoView |= key == "--gtao-view";
            viewer.ssgiView |= key == "--ssgi-view";
            viewer.gtaoSpatial |= key == "--gtao-spatial";
            viewer.ssgiSpatial |= key == "--ssgi-spatial";
            viewer.taa |= key == "--taa" || key == "--taa-weights";
            viewer.taaWeights |= key == "--taa-weights";
            viewer.grid |= key == "--grid";
            viewer.spin |= key == "--spin";
            viewer.shadowCache |= key == "--shadow-cache" || key == "--shadow-split";
            viewer.shadowSplit |= key == "--shadow-split";
            viewer.csm |= key == "--csm" || key == "--csm-view";
            viewer.csmView |= key == "--csm-view";
            viewer.noInstancing |= key == "--no-instancing";
            viewer.cpuCulling |= key == "--cpu-culling";
            viewer.noBindless |= key == "--no-bindless";
            viewer.hiZ |= key == "--hiz";
            viewer.temporalHiZ |= key == "--temporal-hiz";
            viewer.smoothLod |= key == "--lod-smooth";
            if ((key == "--lod" || key == "--lod-smooth") && !viewer.lodPixels)
                viewer.lodPixels = 1.f;
            if (key == "--pcss" && !viewer.pcssRadius)
                viewer.pcssRadius = viewer.defaultRadius;
            if (key == "--shadow-lod" && !viewer.shadowTexels)
                viewer.shadowTexels = 1.f;
            return Argument::Accepted;
        }
        return Argument::Unhandled;
    }

    static Argument waterValue(GltfViewerOptions& viewer, std::string_view id,
                               std::string_view key, std::string_view value)
    {
        if (key == "--water-reflection-updates")
        {
            if (id != "84" || (value != "adaptive" && value != "always"))
            {
                std::cerr << "Use 84 --water-reflection-updates adaptive|always.\n";
                return Argument::Invalid;
            }
            viewer.enableWater();
            viewer.terrain->shading.adaptiveWater = value == "adaptive";
            return Argument::Accepted;
        }
        if (key == "--water-scheduling")
        {
            if (id != "84" || (value != "staggered" && value != "independent"))
            {
                std::cerr << "Use 84 --water-scheduling staggered|independent.\n";
                return Argument::Invalid;
            }
            viewer.enableWater();
            viewer.terrain->shading.staggerWater = value == "staggered";
            return Argument::Accepted;
        }
        if (key == "--water-resolution")
        {
            if (id != "84" || (value != "adaptive" && value != "half" && value != "quarter"))
            {
                std::cerr << "Use 84 --water-resolution adaptive|half|quarter.\n";
                return Argument::Invalid;
            }
            viewer.enableWater();
            using Shading = HeightField::Shading;
            viewer.terrain->shading.waterResolution = value == "adaptive" ? Shading::WaterAdaptive :
                                                      value == "half" ? Shading::WaterHalf : Shading::WaterQuarter;
            return Argument::Accepted;
        }
        if (key == "--reflection-interval" || key == "--reflection-reprojection")
        {
            const bool reprojection = key == "--reflection-reprojection";
            const int low = reprojection ? 0 : 1, high = reprojection ? 3 : 16;
            int interval{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), interval);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                interval < low || interval > high)
            {
                std::cerr << "Use 84 " << key << " " << low << ".." << high << ".\n";
                return Argument::Invalid;
            }
            viewer.enableWater();
            if (reprojection)
                viewer.terrain->shading.reflectionReprojection = interval;
            else
                viewer.terrain->shading.reflectionInterval = interval;
            return Argument::Accepted;
        }
        if (key == "--underwater-view")
        {
            if (id != "84" || (value != "off" && value != "scene" && value != "tir"))
            {
                std::cerr << "Use 84 --underwater-view off|scene|tir.\n";
                return Argument::Invalid;
            }
            viewer.enableWater();
            viewer.terrain->shading.underwaterView = value == "off" ? 0 : value == "scene" ? 1 : 2;
            return Argument::Accepted;
        }
        if (key == "--water-reflection-mode")
        {
            if (id != "84" || (value != "planar" && value != "screen"))
            {
                std::cerr << "Use 84 --water-reflection-mode planar|screen.\n";
                return Argument::Invalid;
            }
            viewer.enableWater();
            viewer.terrain->shading.planarWater = value == "planar";
            return Argument::Accepted;
        }
        if (key == "--water-ripples" || key == "--water-splashes" || key == "--boat-wakes" ||
            key == "--bow-waves" || key == "--wake-foam" ||
            key == "--propeller-wash" || key == "--engine-spray")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= 2.f))
            {
                std::cerr << "Use 84 " << key << " 0..2.\n";
                return Argument::Invalid;
            }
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
            return Argument::Accepted;
        }
        if (key == "--water-exit-drops" || key == "--lens-drain-seconds")
        {
            const bool duration = key == "--lens-drain-seconds";
            const float low = duration ? .25f : 0.f;
            const float high = duration ? 15.f : 1.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= low && number <= high))
            {
                std::cerr << "Use 84 " << key << " " << low << ".." << high << ".\n";
                return Argument::Invalid;
            }
            viewer.enableWater();
            (duration ? viewer.droplets.drainSeconds : viewer.droplets.exitDrops) = number;
            return Argument::Accepted;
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
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= low[index] && number <= high[index]))
            {
                std::cerr << "Use 84 " << key << " " << low[index] << ".." << high[index] << ".\n";
                return Argument::Invalid;
            }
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
            return Argument::Accepted;
        }
        return Argument::Unhandled;
    }

    static Argument navigationValue(GltfViewerOptions& viewer, std::string_view id,
                                    std::string_view key, std::string_view value)
    {
        if (key == "--boat-pathfinding" || key == "--boat-grid")
        {
            const bool planner = key == "--boat-pathfinding";
            if (id != "84" || (value != "on" && value != "off" && !(planner && value == "hybrid")))
            {
                std::cerr << "Use 84 " << key << (planner ? " on|off|hybrid.\n" : " on|off.\n");
                return Argument::Invalid;
            }
            auto& radar = viewer.radar;
            if (planner)
            {
                radar.pathfinding = value != "off";
                radar.hybrid = value == "hybrid";
            }
            else
                radar.showGrid = value == "on";
            return Argument::Accepted;
        }
        if (key == "--boat-reservations")
        {
            if (id != "84" || (value != "on" && value != "off" && value != "shared" &&
                                                value != "predictive" && value != "wave" && value != "lookahead" &&
                                                value != "adaptive"))
            {
                std::cerr << "Use 84 --boat-reservations on|off|shared|predictive|wave|lookahead|adaptive.\n";
                return Argument::Invalid;
            }
            auto& traffic = viewer.traffic;
            traffic.reservations = value != "off";
            traffic.adaptive = value == "adaptive";
            traffic.lookahead = value == "lookahead" || traffic.adaptive;
            traffic.greenWave = value == "wave" || traffic.lookahead;
            traffic.predictive = value == "predictive" || traffic.greenWave;
            traffic.sharedPassage = value == "shared" || traffic.predictive;
            return Argument::Accepted;
        }
        if (key == "--boat-avoidance" || key == "--boat-colregs" || key == "--boat-turn-control" ||
            key == "--boat-debug" || key == "--boat-pursuit")
        {
            if (id != "84" || (value != "on" && value != "off"))
            {
                std::cerr << "Use 84 " << key << " on|off.\n";
                return Argument::Invalid;
            }
            if (key == "--boat-debug")
                viewer.navigationDebug = value == "on";
            else if (key == "--boat-pursuit")
                viewer.traffic.network.pursuit = value == "on";
            else if (key == "--boat-turn-control")
                viewer.traffic.network.turnControl = value == "on";
            else if (key == "--boat-colregs")
                viewer.traffic.colregs = value == "on";
            else
                viewer.avoidance = value == "on";
            return Argument::Accepted;
        }
        if (key == "--boat-map")
        {
            if (id != "84" || (value != "off" && value != "north" && value != "heading"))
            {
                std::cerr << "Use 84 --boat-map off|north|heading.\n";
                return Argument::Invalid;
            }
            viewer.radar.visible = value != "off";
            viewer.radar.northUp = value == "north";
            if (viewer.radar.visible)
            {
                viewer.enableWater();
                viewer.buoyancy.enabled = true;
                if (viewer.boatHud == Eugenix::Vulkan::Tutorial::BoatDashboard::Auto)
                    viewer.boatHud = Eugenix::Vulkan::Tutorial::BoatDashboard::On;
            }
            return Argument::Accepted;
        }
        if (key == "--boat-hud")
        {
            if (id != "84" || (value != "off" && value != "on" && value != "only"))
            {
                std::cerr << "Use 84 --boat-hud off|on|only.\n";
                return Argument::Invalid;
            }
            using Hud = Eugenix::Vulkan::Tutorial::BoatDashboard;
            viewer.boatHud = value == "off" ? Hud::Off : Hud::On;
            viewer.instrumentsOnly = value == "only";
            if (value != "off")
            {
                viewer.enableWater();
                viewer.buoyancy.enabled = true;
            }
            return Argument::Accepted;
        }
        if (key == "--boat-camera")
        {
            if (id != "84" || (value != "free" && value != "follow" && value != "chase"))
            {
                std::cerr << "Use 84 --boat-camera free|follow|chase.\n";
                return Argument::Invalid;
            }
            using Rig = Eugenix::Vulkan::Tutorial::BoatCamera;
            viewer.boatCamera.mode = value == "follow" ? Rig::Follow : value == "chase" ? Rig::Chase : Rig::Free;
            if (viewer.boatCamera.mode != Rig::Free)
            {
                viewer.enableWater();
                viewer.buoyancy.enabled = true;
            }
            return Argument::Accepted;
        }
        {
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
                if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                    !(number >= control.low && number <= control.high))
                {
                    std::cerr << "Use 84 " << key << " " << control.low << ".." << control.high << ".\n";
                    return Argument::Invalid;
                }
                viewer.enableWater();
                motion.enabled = true;
                motion.steering |= control.steering;
                motion.collisions |= key == "--boat-restitution";
                viewer.radar.dock |= key == "--boat-dock-heading";
                control.setting = number;
                return Argument::Accepted;
            }
        }
        return Argument::Unhandled;
    }

    static Argument routesValue(GltfViewerOptions& viewer, std::string_view id,
                                std::string_view key, std::string_view value)
    {
        if (key == "--water-impact" || key == "--water-current" || key == "--boat-waypoint" ||
            key == "--boat-ai-waypoint" || key == "--boat-channel" || key == "--boat-fairway" || key == "--boat-network")
        {
            const auto parse = [](std::string_view text, float& number)
            {
                const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
                return error == std::errc{} && end == text.data() + text.size() && std::isfinite(number);
            };
            auto& traffic = viewer.traffic;
            if (key == "--boat-network")
            {
                if (id != "84" || (value != "demo" && value != "intersection" && value != "corridor") ||
                    traffic.channel.enabled || traffic.network.enabled)
                {
                    std::cerr << "Use 84 --boat-network demo|intersection|corridor without other channel or network options.\n";
                    return Argument::Invalid;
                }
                if (value == "intersection")
                    traffic.network.intersection();
                else if (value == "corridor")
                    traffic.network.corridor();
                else
                    traffic.network.demo();
                traffic.network.enabled = true;
                return Argument::Accepted;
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
                if (id != "84" || traffic.channel.enabled || traffic.network.links.size() >= BoatNetwork::capacity ||
                    !fields({&edge.a.x, &edge.a.y, &edge.b.x, &edge.b.y, &edge.width, &edge.gap, &link.control.x, &link.control.y}) ||
                    !link.valid())
                {
                    std::cerr << "Use 84 --boat-fairway Ax,Az,Bx,Bz,width,gap,Cx,Cz with a smooth curve "
                                 "(up to 24 links, incompatible with --boat-channel).\n";
                    return Argument::Invalid;
                }
                traffic.network.enabled = true;
                traffic.network.links.push_back(link);
                return Argument::Accepted;
            }
            if (key == "--boat-channel")
            {
                Eugenix::Vulkan::Tutorial::BoatChannel channel;
                if (id != "84" || traffic.network.enabled ||
                    !fields({&channel.a.x, &channel.a.y, &channel.b.x, &channel.b.y, &channel.width, &channel.gap}) ||
                    !channel.valid())
                {
                    std::cerr << "Use 84 --boat-channel Ax,Az,Bx,Bz,width,gap with length >= 0.4, "
                                 "width 0.2..10 and gap 0..width-0.16.\n";
                    return Argument::Invalid;
                }
                channel.enabled = true;
                viewer.traffic.channel = channel;
                return Argument::Accepted;
            }
            size_t vessel{};
            if (key == "--boat-ai-waypoint")
            {
                const auto comma = value.find(',');
                const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), vessel);
                if (id != "84" || comma == std::string_view::npos || error != std::errc{} ||
                    end != value.data() + comma || !vessel)
                {
                    std::cerr << "Use 84 --boat-ai-waypoint N,X,Z with a 1-based hull number.\n";
                    return Argument::Invalid;
                }
                value.remove_prefix(comma + 1);
            }
            const auto split = value.find(',');
            glm::vec2 point{};
            if (id != "84" || split == std::string_view::npos ||
                !parse(value.substr(0, split), point.x) || !parse(value.substr(split + 1), point.y) ||
                (key == "--water-current" && (std::abs(point.x) > 1.f || std::abs(point.y) > 1.f)))
            {
                std::cerr << "Use 84 " << key << (key == "--water-current" ? " X,Z in -1..1.\n" : " X,Z.\n");
                return Argument::Invalid;
            }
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
                    return Argument::Invalid;
                }
                viewer.enableTraffic();
            }
            else if (key == "--boat-waypoint")
            {
                using namespace Eugenix::Vulkan::Tutorial;
                if (viewer.radar.waypoints.size() >= BoatRoute::capacity)
                {
                    std::cerr << "Use at most " << BoatRoute::capacity << " waypoints.\n";
                    return Argument::Invalid;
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
            return Argument::Accepted;
        }
        return Argument::Unhandled;
    }

    static Argument vegetationValue(GltfViewerOptions& viewer, std::string_view id,
                                    std::string_view key, std::string_view value)
    {
        if (key == "--leaf-transmission" || key == "--leaf-thickness")
        {
            const bool thickness = key == "--leaf-thickness";
            const float lo = thickness ? .1f : 0.f;
            const float hi = thickness ? 4.f : 1.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= lo && number <= hi))
            {
                std::cerr << "Use 84 " << key << " " << lo << ".." << hi << ".\n";
                return Argument::Invalid;
            }
            auto& leaf = viewer.leaves;
            (thickness ? leaf.thickness : leaf.transmission) = number;
            return Argument::Accepted;
        }
        if (key == "--moisture" || key == "--biome-scale")
        {
            const bool scale = key == "--biome-scale";
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= (scale ? .25f : 0.f) && number <= (scale ? 4.f : 1.f)))
            {
                std::cerr << (scale ? "Use 84 --biome-scale 0.25..4.\n" : "Use 84 --moisture 0..1.\n");
                return Argument::Invalid;
            }
            viewer.enableForest(true);
            auto& climate = viewer.terrain->shading.climate;
            (scale ? climate.z : climate.y) = number;
            return Argument::Accepted;
        }
        if (key == "--stream-seed")
        {
            uint32_t seed{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), seed);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() || seed > 65535)
            {
                std::cerr << "Use 84 --stream-seed 0..65535.\n";
                return Argument::Invalid;
            }
            auto& terrain = viewer.terrain;
            if (!terrain)
                terrain.emplace();
            terrain->streaming = true;
            terrain->streamSeed = seed;
            return Argument::Accepted;
        }
        if (key == "--impostor-pixels")
        {
            float pixels{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), pixels);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(pixels >= 1.f && pixels <= 512.f))
            {
                std::cerr << "Use 84 --impostor-pixels 1..512.\n";
                return Argument::Invalid;
            }
            viewer.enableGrove().impostorPixels = pixels;
            return Argument::Accepted;
        }
        if (key == "--tree-count" || key == "--bush-count" || key == "--grove-seed")
        {
            uint32_t number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                number > (key == "--grove-seed" ? 65535u : 256u))
            {
                std::cerr << "Use 84 --tree-count 0..256 --bush-count 0..256 --grove-seed 0..65535.\n";
                return Argument::Invalid;
            }
            auto& grove = viewer.enableGrove();
            if (key == "--grove-seed")
                grove.seed = number;
            else
                (key == "--tree-count" ? grove.trees : grove.bushes).limit = number;
            return Argument::Accepted;
        }
        if (key == "--terrain-detail")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 2.f))
            {
                std::cerr << "Use 84 --terrain-detail 0..2.\n";
                return Argument::Invalid;
            }
            auto& terrain = viewer.terrain;
            if (!terrain)
                terrain.emplace();
            terrain->shading.detailStrength = strength;
            return Argument::Accepted;
        }
        if (key == "--terrain-material")
        {
            auto& terrain = viewer.terrain;
            if (!terrain)
                terrain.emplace();
            auto& shading = terrain->shading;
            const auto mode = std::ranges::find(shading.names, value);
            if (id != "84" || mode == shading.names.end())
            {
                std::cerr << "Use 84 --terrain-material baked|planar|triplanar|weights.\n";
                return Argument::Invalid;
            }
            shading.mode = int(mode - shading.names.begin());
            return Argument::Accepted;
        }
        if (key == "--terrain-height" || key == "--grass-slope" || key == "--distance-fog")
        {
            const float limit = key == "--terrain-height" ? 2.f : key == "--distance-fog" ? .5f : 80.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= limit))
            {
                std::cerr << "Use 84 " << key << " 0.." << limit << ".\n";
                return Argument::Invalid;
            }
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
            return Argument::Accepted;
        }
        if (key == "--grass-density" || key == "--grass-seed" || key == "--grass-height")
        {
            auto& grass = viewer.grass;
            if (!grass)
                grass.emplace();
            const auto parse = [&](auto& number, auto lo, auto hi)
            {
                const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
                return id == "84" && error == std::errc{} && end == value.data() + value.size() &&
                       number >= lo && number <= hi;
            };
            if (key == "--grass-density" ? !parse(grass->rows, 4u, 32u) :
                key == "--grass-seed" ? !parse(grass->seed, 0u, 65535u) : !parse(grass->height, .25f, 2.f))
            {
                std::cerr << "Use 84 --grass-density 4..32 --grass-seed 0..65535 --grass-height 0.25..2.\n";
                return Argument::Invalid;
            }
            return Argument::Accepted;
        }
        if (key == "--wind-material" || key == "--foliage-material")
        {
            int index{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), index);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() || index < 0)
            {
                std::cerr << "Use 84 " << key << " index.\n";
                return Argument::Invalid;
            }
            if (key == "--foliage-material")
                viewer.foliageMaterial = index;
            else
            {
                viewer.windMaterial = index;
                viewer.wind = true;
            }
            return Argument::Accepted;
        }
        if (key == "--wind-strength" || key == "--wind-speed" || key == "--wind-azimuth")
        {
            const float lo = key == "--wind-azimuth" ? -180.f : 0.f;
            const float hi = key == "--wind-azimuth" ? 180.f : key == "--wind-speed" ? 4.f : 2.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= lo && number <= hi))
            {
                std::cerr << "Use 84 " << key << " " << lo << ".." << hi << ".\n";
                return Argument::Invalid;
            }
            viewer.wind = true;
            if (key == "--wind-azimuth")
                viewer.windAzimuth = number;
            else if (key == "--wind-speed")
                viewer.windSpeed = number;
            else
                viewer.windStrength = number;
            return Argument::Accepted;
        }
        return Argument::Unhandled;
    }

    static Argument materialsValue(GltfViewerOptions& viewer, std::string_view id,
                                   std::string_view key, std::string_view value)
    {
        if (key == "--emissive-strength")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 16.f))
            {
                std::cerr << "Use 84 --emissive-strength 0..16.\n";
                return Argument::Invalid;
            }
            viewer.emission.strength = strength;
            return Argument::Accepted;
        }
        if (key == "--emissive-material")
        {
            int index{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), index);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() || index < -1)
            {
                std::cerr << "Use 84 --emissive-material index (-1 for all materials).\n";
                return Argument::Invalid;
            }
            viewer.emission.material = index;
            return Argument::Accepted;
        }
        if (key == "--local-lights")
        {
            using Viewer = GltfViewerOptions;
            const auto& modes = Viewer::lightModes;
            const auto found = std::find(std::begin(modes), std::end(modes), value);
            if (id != "84" || found == std::end(modes))
            {
                std::cerr << "Use 84 --local-lights off, points, spots or mixed.\n";
                return Argument::Invalid;
            }
            viewer.localLights = Viewer::LightPreset(found - std::begin(modes));
            return Argument::Accepted;
        }
        if (key == "--local-intensity")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 4.f))
            {
                std::cerr << "Use 84 --local-intensity in [0, 4].\n";
                return Argument::Invalid;
            }
            viewer.localIntensity = strength;
            return Argument::Accepted;
        }
        if (key == "--pom")
        {
            float depth{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), depth);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(depth >= 0.f && depth <= .1f))
            {
                std::cerr << "Use 84 --pom depth in [0, 0.1].\n";
                return Argument::Invalid;
            }
            viewer.parallaxDepth = depth;
            return Argument::Accepted;
        }
        if (key == "--pom-material")
        {
            size_t index{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), index);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size())
            {
                std::cerr << "Use 84 --pom-depth file.png --pom-material index.\n";
                return Argument::Invalid;
            }
            viewer.depthMaterial = index;
            return Argument::Accepted;
        }
        if (key == "--anisotropy")
        {
            unsigned af{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), af);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !std::has_single_bit(af) || af > 16)
            {
                std::cerr << "Use 84 --anisotropy 1, 2, 4, 8 or 16.\n";
                return Argument::Invalid;
            }
            viewer.anisotropy = af;
            return Argument::Accepted;
        }
        if (key == "--mip-bias")
        {
            float bias{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), bias);
            if (id != "84" || (value != "auto" &&
                (error != std::errc{} || end != value.data() + value.size() || !(bias >= -1.f && bias <= 1.f))))
            {
                std::cerr << "Use 84 --mip-bias auto or a value in [-1, 1].\n";
                return Argument::Invalid;
            }
            if (value == "auto")
                viewer.mipBias.reset();
            else
                viewer.mipBias = bias;
            return Argument::Accepted;
        }
        if (key == "--specular-aa")
        {
            if (id != "84" || (value != "off" && value != "classic" && value != "filtered"))
            {
                std::cerr << "Use 84 --specular-aa off, classic or filtered.\n";
                return Argument::Invalid;
            }
            using Mode = decltype(viewer.specularAA);
            viewer.specularAA = value == "off" ? Mode::Off :
                                            value == "classic" ? Mode::Classic : Mode::Filtered;
            return Argument::Accepted;
        }
        if (key == "--probes")
        {
            if (id != "84" || (value != "global" && value != "local" && value != "corrected"))
            {
                std::cerr << "Use 84 --probes global, local or corrected.\n";
                return Argument::Invalid;
            }
            using Mode = decltype(viewer.probes)::value_type;
            viewer.probes = value == "global" ? Mode::Global :
                                        value == "local" ? Mode::Local : Mode::Corrected;
            return Argument::Accepted;
        }
        return Argument::Unhandled;
    }

    static Argument lightingValue(GltfViewerOptions& viewer, std::string_view id,
                                  std::string_view key, std::string_view value)
    {
        if (key == "--cloud-cover" || key == "--cloud-density" || key == "--cloud-speed")
        {
            const float minimum = key == "--cloud-density" ? .001f : 0.f;
            const float maximum = key == "--cloud-density" ? .08f : key == "--cloud-speed" ? 120.f : 1.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [" << minimum << ", " << maximum << "].\n";
                return Argument::Invalid;
            }
            viewer.physicalSky = viewer.clouds = true;
            if (key == "--cloud-cover")
                viewer.cloudCover = number;
            else if (key == "--cloud-speed")
                viewer.cloudSpeed = number;
            else
                viewer.cloudDensity = number;
            return Argument::Accepted;
        }
        if (key == "--sun-elevation" || key == "--sun-azimuth")
        {
            const bool elevation = key == "--sun-elevation";
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(elevation ? number >= 0.f && number <= 89.f : number >= -180.f && number <= 180.f))
            {
                std::cerr << "Use 84 --sun-elevation 0..89 or --sun-azimuth -180..180 (degrees).\n";
                return Argument::Invalid;
            }
            (elevation ? viewer.sunElevation : viewer.sunAzimuth) = number;
            return Argument::Accepted;
        }
        if (key == "--ibl-intensity" || key == "--ibl-yaw")
        {
            const bool yaw = key == "--ibl-yaw";
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(yaw ? number >= -180.f && number <= 180.f : number >= .01f && number <= 4.f))
            {
                std::cerr << "Use 84 --ibl-intensity 0.01..4 or --ibl-yaw -180..180 (degrees).\n";
                return Argument::Invalid;
            }
            viewer.ibl = true;
            (yaw ? viewer.yaw : viewer.intensity) = number;
            return Argument::Accepted;
        }
        if (key == "--shaft-strength")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 2.f))
            {
                std::cerr << "Use 84 --shaft-strength 0..2.\n";
                return Argument::Invalid;
            }
            viewer.volumetrics = viewer.volume.godRays = true;
            viewer.volume.shaftStrength = strength;
            return Argument::Accepted;
        }
        if (key == "--volume-view")
        {
            if (id != "84" ||
                (value != "scatter" && value != "transmittance" && value != "visibility" && value != "local"))
            {
                std::cerr << "Use 84 --volume-view scatter, transmittance, visibility or local.\n";
                return Argument::Invalid;
            }
            using View = decltype(viewer.volume.view);
            viewer.volumetrics = true;
            viewer.volume.view = value == "scatter" ? View::Scatter :
                                 value == "transmittance" ? View::Transmittance :
                                 value == "local" ? View::Local : View::Visibility;
            if (value == "local" && !viewer.localLights)
                viewer.localLights = decltype(viewer.localLights)::value_type::Mixed;
            return Argument::Accepted;
        }
        if (key == "--volume-density" || key == "--volume-range" ||
            key == "--volume-falloff" || key == "--volume-anisotropy" || key == "--volume-local")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float minimum = key == "--volume-range" ? .25f : key == "--volume-anisotropy" ? -.8f : 0.f;
            const float maximum = key == "--volume-range" ? 40.f : key == "--volume-anisotropy" ? .85f :
                                  (key == "--volume-falloff" || key == "--volume-local") ? 4.f : 1.f;
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " " << minimum << ".." << maximum << ".\n";
                return Argument::Invalid;
            }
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
            return Argument::Accepted;
        }
        if (key == "--contact-length" || key == "--contact-thickness" || key == "--contact-strength")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float minimum = key == "--contact-length" ? .01f : key == "--contact-thickness" ? .005f : 0.f;
            const float maximum = key == "--contact-thickness" ? .25f : 1.f;
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " " << minimum << ".." << maximum << ".\n";
                return Argument::Invalid;
            }
            viewer.contacts = true;
            if (key == "--contact-length")
                viewer.contactLength = number;
            else if (key == "--contact-thickness")
                viewer.contactThickness = number;
            else
                viewer.contactStrength = number;
            return Argument::Accepted;
        }
        return Argument::Unhandled;
    }

    static Argument cameraEffectsValue(GltfViewerOptions& viewer, std::string_view id,
                                       std::string_view key, std::string_view value)
    {
        if (key == "--blur-view")
        {
            auto& blur = viewer.blur;
            using View = decltype(blur.view);
            if (id != "84" ||
                (value != "scene" && value != "velocity" && value != "tiles" && value != "neighbors"))
            {
                std::cerr << "Use 84 --blur-view scene|velocity|tiles|neighbors.\n";
                return Argument::Invalid;
            }
            blur.shutter.enabled = true;
            blur.view = value == "tiles" ? View::Tiles : value == "neighbors" ? View::Neighbors :
                        value == "velocity" ? View::Velocity : View::Scene;
            return Argument::Accepted;
        }
        if (key == "--blur-pairs")
        {
            int pairs{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), pairs);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                pairs < 2 || pairs > 12)
            {
                std::cerr << "Use 84 --blur-pairs in [2, 12].\n";
                return Argument::Invalid;
            }
            auto& shutter = viewer.blur.shutter;
            shutter.enabled = true;
            shutter.pairs = pairs;
            return Argument::Accepted;
        }
        if (key == "--shutter-angle" || key == "--blur-radius")
        {
            const bool angle = key == "--shutter-angle";
            const float minimum = angle ? 0.f : 1.f;
            const float maximum = angle ? 360.f : 16.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [" << minimum << ", " << maximum << "].\n";
                return Argument::Invalid;
            }
            auto& shutter = viewer.blur.shutter;
            shutter.enabled = true;
            (angle ? shutter.angle : shutter.radius) = number;
            return Argument::Accepted;
        }
        if (key == "--focus-distance" || key == "--dof-pupil" || key == "--dof-radius" || key == "--bokeh-boost")
        {
            const float minimum = key == "--focus-distance" ? .1f : key == "--dof-radius" ? 1.f : 0.f;
            const float maximum = key == "--dof-radius" ? 20.f : key == "--bokeh-boost" ? 2.f : 100.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [" << minimum << ", " << maximum << "].\n";
                return Argument::Invalid;
            }
            auto& dof = viewer.dof;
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
            return Argument::Accepted;
        }
        if (key == "--grade")
        {
            if (id != "84" || value.empty() || !viewer.grade.configure(value))
            {
                std::cerr << "Use 84 --grade off, neutral, cinema, golden or noir.\n";
                return Argument::Invalid;
            }
            return Argument::Accepted;
        }
        if (key == "--grade-strength")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(strength >= 0.f && strength <= 1.f))
            {
                std::cerr << "Use 84 --grade-strength 0..1.\n";
                return Argument::Invalid;
            }
            viewer.grade.strength = strength;
            return Argument::Accepted;
        }
        if (key == "--bloom-strength" || key == "--bloom-threshold" ||
            key == "--lens-streaks" || key == "--lens-ghosts")
        {
            const float maximum = key == "--bloom-threshold" ? 8.f : key == "--lens-ghosts" ? .25f : .5f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [0, " << maximum << "].\n";
                return Argument::Invalid;
            }
            auto& bloom = viewer.bloom;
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
            return Argument::Accepted;
        }
        if (key == "--exposure-ev" || key == "--adapt-dark" || key == "--adapt-bright")
        {
            const bool ev = key == "--exposure-ev";
            const float minimum = ev ? -3.f : .1f;
            const float maximum = ev ? 3.f : 10.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " in [" << minimum << ", " << maximum << "].\n";
                return Argument::Invalid;
            }
            auto& exposure = viewer.exposure;
            exposure.automatic = true;
            if (ev)
                exposure.compensation = number;
            else if (key == "--adapt-dark")
                exposure.darkRate = number;
            else
                exposure.brightRate = number;
            return Argument::Accepted;
        }
        return Argument::Unhandled;
    }

    static Argument screenEffectsValue(GltfViewerOptions& viewer, std::string_view id,
                                       std::string_view key, std::string_view value)
    {
        if (key == "--gtao-radius" || key == "--gtao-strength" || key == "--gtao-history")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float minimum = key == "--gtao-radius" ? .02f : 0.f;
            const float maximum = key == "--gtao-radius" ? 3.f : key == "--gtao-history" ? .98f : 1.f;
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " " << minimum << ".." << maximum << ".\n";
                return Argument::Invalid;
            }
            viewer.gtao = true;
            if (key == "--gtao-radius")
                viewer.gtaoRadius = number;
            else if (key == "--gtao-strength")
                viewer.gtaoStrength = number;
            else
                viewer.gtaoHistory = number;
            return Argument::Accepted;
        }
        if (key == "--rain-intensity" || key == "--wetness" ||
            key == "--drop-density" || key == "--drop-refraction")
        {
            const float maximum = key == "--drop-refraction" ? 2.f : 1.f;
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " 0.." << maximum << ".\n";
                return Argument::Invalid;
            }
            if (key == "--drop-density" || key == "--drop-refraction")
            {
                auto& drops = viewer.droplets;
                drops.enabled = true;
                (key == "--drop-density" ? drops.density : drops.refraction) = number;
            }
            else
                (key == "--wetness" ? viewer.wetness : viewer.rainfall) = number;
            return Argument::Accepted;
        }
        if (key == "--ssgi-radius" || key == "--ssgi-strength" || key == "--ssgi-history")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float minimum = key == "--ssgi-radius" ? .05f : 0.f;
            const float maximum = key == "--ssgi-radius" ? 6.f : key == "--ssgi-history" ? .98f : 4.f;
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= minimum && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " " << minimum << ".." << maximum << ".\n";
                return Argument::Invalid;
            }
            viewer.ssgi = true;
            if (key == "--ssgi-radius")
                viewer.ssgiRadius = number;
            else if (key == "--ssgi-strength")
                viewer.ssgiStrength = number;
            else
                viewer.ssgiHistory = number;
            return Argument::Accepted;
        }
        if (key == "--drs")
        {
            if (id != "84" || value.empty() || !viewer.drs.configure(value))
            {
                std::cerr << "Use 84 --drs off or a target FPS in [30, 360].\n";
                return Argument::Invalid;
            }
            return Argument::Accepted;
        }
        if (key == "--tsr")
        {
            uint32_t scale{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), scale);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                (scale != 100 && scale != 85 && scale != 75 && scale != 67))
            {
                std::cerr << "Use 84 --tsr 100|85|75|67 (100 selects native TAA).\n";
                return Argument::Invalid;
            }
            viewer.taa = true;
            viewer.tsrScale = scale;
            return Argument::Accepted;
        }
        if (key == "--taa-stability")
        {
            if (id != "84" || (value != "on" && value != "off"))
            {
                std::cerr << "Use 84 --taa-stability on|off.\n";
                return Argument::Invalid;
            }
            viewer.taa = true;
            viewer.taaStability = value == "on";
            return Argument::Accepted;
        }
        if (key == "--taa-sharpness" || key == "--taa-anti-ghost" || key == "--taa-history")
        {
            float number{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
            const float maximum = key == "--taa-history" ? .98f : 1.f;
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(number >= 0.f && number <= maximum))
            {
                std::cerr << "Use 84 " << key << " 0.." << maximum << ".\n";
                return Argument::Invalid;
            }
            viewer.taa = true;
            if (key == "--taa-sharpness")
                viewer.taaSharpness = number;
            else if (key == "--taa-anti-ghost")
                viewer.taaAntiGhosting = number;
            else
                viewer.taaHistory = number;
            return Argument::Accepted;
        }
        return Argument::Unhandled;
    }

    static Argument sceneValue(GltfViewerOptions& viewer, std::string_view id,
                               std::string_view key, std::string_view value)
    {
        if (key == "--pcss-radius")
        {
            float degrees{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), degrees);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(degrees >= .1f && degrees <= 2.f))
            {
                std::cerr << "Use 84 --pcss-radius 0.1..2 (degrees).\n";
                return Argument::Invalid;
            }
            viewer.pcssRadius = degrees;
            return Argument::Accepted;
        }
        if (key == "--lod-pixels" || key == "--shadow-lod-texels")
        {
            float pixels{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), pixels);
            if (id != "84" || error != std::errc{} || end != value.data() + value.size() ||
                !(pixels == 0.f || (pixels >= .01f && pixels <= 64.f)))
            {
                std::cerr << "Use 84 " << key << " 0 (off) or 0.01..64.\n";
                return Argument::Invalid;
            }
            if (key == "--shadow-lod-texels")
                viewer.shadowTexels = pixels;
            else
                viewer.lodPixels = pixels;
            return Argument::Accepted;
        }
        if (key == "--scene" || key == "--heightmap" || key == "--splatmap" || key == "--detail-map" ||
            key == "--ibl-hdr" || key == "--pom-depth")
        {
            // Resolve relative paths before switching to the assets directory.
            std::error_code ec;
            const auto path = std::filesystem::absolute(value, ec);
            if (ec || value.empty())
                return Argument::Invalid;
            if (key == "--splatmap" || key == "--detail-map")
            {
                auto& terrain = viewer.terrain;
                if (!terrain)
                    terrain.emplace();
                auto& file = key == "--splatmap" ? terrain->splatFile : terrain->detailFile;
                if (id != "84" || !file.empty())
                {
                    std::cerr << "Use 84 " << key << " file.png.\n";
                    return Argument::Invalid;
                }
                file = key == "--splatmap" && value == "demo" ? std::filesystem::path("demo") : path;
            }
            else if (key == "--heightmap")
            {
                auto& terrain = viewer.terrain;
                if (id != "84" || (terrain && !terrain->file.empty()))
                {
                    std::cerr << "Use 84 --heightmap file.png.\n";
                    return Argument::Invalid;
                }
                if (!terrain)
                    terrain.emplace();
                terrain->file = path;
            }
            else if (key == "--ibl-hdr")
            {
                if (id != "84" || !viewer.panorama.empty())
                {
                    std::cerr << "Use 84 --ibl-hdr panorama.hdr.\n";
                    return Argument::Invalid;
                }
                viewer.ibl = true;
                viewer.panorama = path;
            }
            else if (key == "--pom-depth")
            {
                if (id != "84" || !viewer.depthMap.empty())
                    return Argument::Invalid;
                viewer.depthMap = path;
            }
            else if (key == "--scene")
            {
                if (id != "84" || !viewer.file.empty())
                {
                    std::cerr << "Use 84 --scene file.gltf or 84 --scene file.glb.\n";
                    return Argument::Invalid;
                }
                viewer.file = path;
            }
            return Argument::Accepted;
        }
        return Argument::Unhandled;
    }

    Argument viewerValue(SampleOptions& options, std::string_view id, std::string_view key, std::string_view value)
    {
        auto& viewer = *options.viewer;
        if (key == "--pom-shadows" || key == "--local-shadows")
        {
            float strength{};
            const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), strength);
            if (value == "on" || value == "off")
                strength = value == "on" ? 1.f : 0.f;
            else if (error != std::errc{} || end != value.data() + value.size() || !(strength >= 0.f && strength <= 1.f))
            {
                std::cerr << "Use " << key << " off, on or a strength in [0, 1].\n";
                return Argument::Invalid;
            }
            if (id == "85" && key == "--local-shadows")
            {
                options.gameShadows = strength;
                return Argument::Accepted;
            }
            if (id != "84")
                return Argument::Invalid;
            if (key == "--local-shadows")
                viewer.localShadows = strength;
            else
                viewer.parallaxShadows = strength;
            return Argument::Accepted;
        }

        for (auto parse : {waterValue, navigationValue, routesValue, vegetationValue, materialsValue,
                           lightingValue, cameraEffectsValue, screenEffectsValue, sceneValue})
        {
            const auto result = parse(viewer, id, key, value);
            if (result != Argument::Unhandled)
                return result;
        }
        return Argument::Unhandled;
    }

    bool validateViewer(GltfViewerOptions& viewer)
    {
        if (viewer.physicalSky && (!viewer.panorama.empty() || viewer.yaw != 0.f))
        {
            std::cerr << "Physical sky replaces --ibl-hdr and follows --sun-azimuth instead of --ibl-yaw.\n";
            return false;
        }
        if (viewer.traceResolution && !viewer.drs.enabled)
        {
            std::cerr << "Use --drs-trace with --drs and a target FPS.\n";
            return false;
        }
        if (viewer.drs.enabled)
        {
            if (viewer.tsrScale != 100)
            {
                std::cerr << "Choose either --drs or a fixed --tsr scale below 100.\n";
                return false;
            }
            viewer.taa = true;
        }
        if (viewer.ssgiView &&
            (viewer.volume.debug() || viewer.contactView || viewer.gtaoView ||
             viewer.taaWeights || viewer.motionView || viewer.ssrView ||
             viewer.csmView))
        {
            std::cerr << "Use --ssgi-view without other diagnostic views.\n";
            return false;
        }
        if (viewer.volume.debug() &&
            (viewer.contactView || viewer.gtaoView || viewer.taaWeights ||
             viewer.motionView || viewer.ssrView || viewer.csmView))
        {
            std::cerr << "Use --volume-view without other diagnostic views.\n";
            return false;
        }
        if (viewer.parallaxShadows && !viewer.parallaxDepth && viewer.depthMap.empty())
        {
            std::cerr << "--pom-shadows requires --pom or --pom-depth.\n";
            return false;
        }
        if (viewer.depthMaterial && viewer.depthMap.empty())
        {
            std::cerr << "--pom-material requires --pom-depth.\n";
            return false;
        }
        if (viewer.contactView &&
            (viewer.gtaoView || viewer.taaWeights || viewer.motionView ||
             viewer.ssrView || viewer.csmView))
        {
            std::cerr << "Use --contact-view without other diagnostic views.\n";
            return false;
        }
        if (viewer.gtaoView &&
            (viewer.taaWeights || viewer.motionView || viewer.ssrView))
        {
            std::cerr << "Use --gtao-view without --taa-weights, --motion-view or --ssr-view.\n";
            return false;
        }
        if (viewer.taaWeights && (viewer.motionView || viewer.ssrView))
        {
            std::cerr << "Use --taa-weights without --motion-view or --ssr-view.\n";
            return false;
        }
        if (viewer.motionView && (viewer.cameraOnly || viewer.ssrView ||
            viewer.ssrFilter != decltype(viewer.ssrFilter)::Temporal))
        {
            std::cerr << "Use --motion-view with motion-enabled temporal SSR and without --ssr-view.\n";
            return false;
        }
        return true;
    }
} // namespace Eugenix::Vulkan::Runner

#pragma once

#include "Buoyancy.h"
#include "Engine/Scene/Camera.h"

namespace Eugenix::Vulkan::Tutorial
{
    // Track the waterline pivot, not the rocking mesh. Follow holds a
    // world azimuth. Chase lags the hull heading, even when reversing.
    struct BoatCamera
    {
        enum Mode { Free, Follow, Chase };
        struct Settings
        {
            int mode = Free;
            float distance = .95f, height = .36f, response = 4.5f, orbit{};
        } settings;

        int active = Free;
        size_t target{};
        float yaw{}, previousHeading{}, arm{}, lift{}, focus{};
        uint32_t avoided{};

        struct Boom
        {
            vec3 pivot;
            vec2 back;
            float distance, height, minimum;
            float rise{}, hullSlope{}, sightHeight{};
            static constexpr float margin = .045f;

            // Pull in before a distant blocker. Very close obstacles
            // require lifting the boom instead of entering the target.
            void avoid(float at, float top)
            {
                const float required = top + margin - pivot.y;
                if (at > distance || required <= height * at / distance)
                    return;
                if (at > minimum + margin)
                    distance = at - margin;
                else
                    rise = std::max(rise, required / std::max(at, .04f));
            }

            // Intersect the horizontal camera segment with a padded box.
            void obstacle(const Hulls::Box& box, float top, bool hull = false)
            {
                if (top + margin <= pivot.y)
                    return;
                const vec2 delta = box.center - vec2(pivot.x, pivot.z);
                float entry = 0.f, exit = distance;
                const auto slab = [&](vec2 axis, float radius)
                {
                    const float p = dot(delta, axis), dir = dot(back, axis);
                    if (std::abs(dir) < 1e-6f)
                        return std::abs(p) <= radius;
                    const float mid = p / dir, span = radius / std::abs(dir);
                    entry = std::max(entry, mid - span);
                    exit = std::min(exit, mid + span);
                    return entry <= exit;
                };
                if (!slab(box.right, box.half.x + margin) ||
                    !slab(Hulls::perpendicular(box.right), box.half.y + margin))
                    return;

                // If the eye is already above another hull, clear its roof
                // by tilting towards the upper part of the subject. Snapping
                // the entire boom in at first contact creates a zoom jump.
                if (hull && pivot.y + height > top + margin)
                {
                    const float slope = (top + margin - pivot.y - sightHeight) / std::max(entry, .04f);
                    hullSlope = std::max(hullSlope, slope);
                }
                else
                    avoid(entry, top);
            }

            void sweep(const InstancedScene& scene, const Buoyancy& motion, const Buoyancy::Body& boat)
            {
                sightHeight = std::min(.7f * boat.height, .6f * height);
                for (const auto& other : motion.bodies)
                {
                    if (&other == &boat || !other.visible)
                        continue;
                    const float top = other.wet ? other.state.x + 2.f * other.height : other.center.y + other.height;
                    obstacle(other.footprint(), top, true);
                }

                // Individual trees and shrubs have bounds in the graph.
                // A batched forest tile is not a single solid obstacle.
                for (const auto& object : scene.objects)
                {
                    if (object.material != scene.groveMaterials[0] && object.material != scene.groveMaterials[1])
                        continue;
                    const auto& range = scene.ranges[object.mesh];
                    const auto& node = scene.graph[object.node];
                    if (range.forest || !node.visible)
                        continue;
                    const auto world = scene.pendingWorld(object.node);
                    const vec3 center(world * vec4(range.bounds.center, 1.f));
                    const mat3 axes = transpose(mat3(world));
                    const auto radius = [&](int i) { return Math::Frustum::ProjectedRadius(range.bounds, axes[i]); };
                    obstacle({{center.x, center.z}, {1, 0}, {radius(0), radius(2)}}, center.y + radius(1));
                }

                // Sample at half a heightfield cell, including the endpoint.
                const int steps = std::max(1, int(std::ceil(2.f * HeightField::scale * distance)));
                const float step = distance / steps;
                for (int i = 1; i <= steps; ++i)
                {
                    const float at = i * step;
                    if (at > distance)
                        break;
                    if (auto bed = scene.lakeBed(vec2(pivot.x, pivot.z) + back * at))
                        avoid(at, *bed);
                }
            }
        };

        bool update(Eugenix::Scene::Camera& camera, const InstancedScene& scene, const Buoyancy& motion, float dt)
        {
            const size_t index = size_t(motion.settings.boat);
            if (settings.mode == Free || !motion.settings.enabled || index >= motion.bodies.size() ||
                !motion.bodies[index].visible || !motion.bodies[index].wet)
            {
                const bool cut = active != Free;
                active = Free;
                return cut;
            }

            const auto& boat = motion.bodies[index];
            const auto box = boat.footprint();
            const bool cut = active != settings.mode || target != boat.node;
            active = settings.mode;
            target = boat.node;
            const float heading = std::atan2(box.right.y, box.right.x);
            const float elapsed = std::clamp(dt, 0.f, .1f);
            const float step = elapsed * settings.response;
            const float gain = -std::expm1(-step);
            if (cut || active == Follow)
                yaw = active == Follow ? 0.f : heading;
            else if (step > 0.f)
            {
                // Exact exponential response to a linearly moving heading.
                // Both deltas take the short path through +/- pi.
                const float period = glm::two_pi<float>();
                const float delta = std::remainder(heading - previousHeading, period);
                const float error = std::remainder(previousHeading - yaw, period);
                yaw = std::remainder(yaw + gain * error + delta * (1.f - gain / step), period);
            }
            previousHeading = heading;
            const vec2 back = Buoyancy::turn({0.f, 1.f}, yaw + radians(settings.orbit));
            const float level = scene.groundShading.water.x;
            const vec3 center(box.center.x, std::max(level, boat.state.x + boat.height), box.center.y);
            const float minimum = std::max(.18f, box.radius(back) + .09f);
            const float wanted = std::max(minimum, settings.distance);
            Boom boom{center, back, wanted, settings.height, minimum};
            boom.sweep(scene, motion, boat);
            // Project the requested position onto the unobstructed line.
            // Split the correction continuously between distance and height.
            const float slope = boom.hullSlope;
            const float excess = boom.sightHeight + slope * boom.distance - boom.height;
            if (excess > 0.f)
                boom.distance = std::max(minimum, boom.distance - excess * slope / (1.f + slope * slope));
            if (boom.distance < wanted || boom.rise * boom.distance > settings.height || excess > 0.f)
                ++avoided;

            // Resolve obstruction immediately and ease back after clearing.
            arm = cut ? boom.distance : std::clamp(glm::mix(arm, boom.distance, gain), minimum, boom.distance);
            const float required = std::max({boom.height, boom.rise * arm, boom.sightHeight + slope * arm});
            lift = cut ? required : std::max(required, glm::mix(lift, required, gain));
            focus = std::hypot(arm, lift);
            camera.SetPosition(center + vec3(back.x * arm, lift, back.y * arm));
            camera.SetAngles(degrees(std::atan2(-back.y, -back.x)), -degrees(std::atan2(lift, arm)));
            return cut;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial

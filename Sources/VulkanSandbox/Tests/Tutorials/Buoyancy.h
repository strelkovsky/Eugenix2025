#pragma once

#include "InstancedScene.h"
#include "Terrain.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace Biomes
    {
        using glm::mat4x2;
        using glm::cos;
#define LAKE_CPU
#include "../../Shaders/GfxBenchmark/BistroLakeWaves.glsl"
#undef LAKE_CPU
    }

    // One rigid floating body per outermost mesh node. Material primitives
    // share its bounds, while attached children inherit the same transform.
    struct Buoyancy
    {
        struct Settings
        {
            bool enabled{};
            float draft = .32f; // Fraction of the fitted height below the mean waterline.
            float response = 1.f;
            float drag = 1.8f; // Inverse seconds to approach the current velocity.
            bool steering{};
            int boat{};
            float throttle{}, rudder{}; // Signed control inputs, positive rudder turns right.
            float sideDrag = 7.f;
        } settings;

        vec2 keyboard{}; // Temporary override of the latched helm controls.

        struct Body
        {
            size_t node{};
            Math::BoundingBox box;
            size_t object{};
            mat4 rest{1.f}, applied{1.f};
            vec3 state{}, velocity{}; // Keel elevation and two world-space slopes.
            vec2 offset{}, speed{}; // World XZ, independent of parent rotation.
            float heading{}, yawRate{}; // Clockwise radians about the waterline pivot.
            bool active{};
        };
        std::vector<Body> bodies;
        uint32_t afloat{}, grounded{}, atBank{}, bankContacts{};
        float peakTilt{}, peakHeave{};

        void prepare(const InstancedScene& scene)
        {
            const auto count = scene.interaction.objects.size();
            std::vector<size_t> byNode(scene.graph.size(), count);
            const auto unassigned = count + 1;
            for (size_t i = 0; i < count; ++i)
                byNode[scene.objects[i].node] = unassigned;

            for (size_t i = 0; i < count; ++i)
            {
                const auto& object = scene.objects[i];
                const auto& node = scene.graph[object.node];
                bool attached = false;
                for (auto parent = node.parent; parent; parent = scene.graph[*parent].parent)
                    if (byNode[*parent] != count)
                    {
                        attached = true;
                        break;
                    }
                if (attached)
                    continue;

                const auto& box = scene.ranges[object.mesh].bounds;
                auto& slot = byNode[object.node];
                if (slot == unassigned)
                {
                    slot = bodies.size();
                    bodies.push_back({object.node, box, i, node.local, node.local});
                    continue;
                }
                auto& body = bodies[slot];
                const auto lo = glm::min(body.box.center - body.box.extents, box.center - box.extents);
                const auto hi = glm::max(body.box.center + body.box.extents, box.center + box.extents);
                body.box = {(lo + hi) * .5f, (hi - lo) * .5f};
            }
        }

        static float elevation(const InstancedScene& scene, vec2 p, float time)
        {
            const auto& water = scene.groundShading;
            // Convert relative waterline amplitudes to viewer world units.
            float height = .22f * water.water.z * Biomes::lakeElevation(
                p - scene.interaction.displacement, time, uint32_t(water.climate.x));
            const auto& hits = scene.interaction;
            for (uint32_t i = 0; i < hits.count; ++i)
            {
                const auto hit = hits.hits[i];
                const float front = length(p - vec2(hit)) - .025f - .66f * hit.z;
                const float q = front / (.085f + .095f * hit.z);
                const float fade = 1.f - glm::smoothstep(1.9f, 2.6f, hit.z);
                height += .27f / 76.f * hits.ripples * hit.w * std::cos(76.f * front) *
                          std::exp(-q * q - 1.35f * hit.z) * fade;
            }
            return height;
        }

        static vec2 turn(vec2 axis, float angle)
        {
            const float c = std::cos(angle), s = std::sin(angle);
            return {c * axis.x - s * axis.y, s * axis.x + c * axis.y};
        }

        // Resolve velocity relative to the water into surge and sway. For
        // each fixed heading, integrate constant thrust and linear drag
        // exactly. Passive hulls keep the isotropic drift model.
        vec2 advance(Body& body, vec2 flow, vec2 right, float dt, bool pilot) const
        {
            const vec2 relative = body.speed - flow;
            const float gain = -std::expm1(-settings.drag * dt);
            if (!pilot)
            {
                body.speed -= relative * gain;
                return flow * dt + relative * (gain / settings.drag);
            }

            // LakeTenders uses local -Z for the bow. Bound top speed when
            // experimenting with very low water resistance.
            const vec2 forward(right.y, -right.x);
            const float throttle = keyboard.x != 0.f ? keyboard.x : settings.throttle;
            const float rudder = keyboard.y != 0.f ? keyboard.y : settings.rudder;
            const float cruise = throttle * std::min(1.5f, .9f / settings.drag);
            const float surge = dot(relative, forward);
            const float sway = dot(relative, right);
            const float lateral = -std::expm1(-settings.sideDrag * dt);
            const float change = (cruise - surge) * gain;
            body.speed += forward * change - right * (sway * lateral);

            // The rudder loses authority at rest and reverses when backing.
            const float through = surge + .5f * change;
            const float target = rudder * std::clamp(through * 3.5f, -2.f, 2.f);
            body.yawRate += (target - body.yawRate) * -std::expm1(-6.f * dt);
            return flow * dt + forward * (cruise * dt - change / settings.drag)
                 + right * (sway * lateral / settings.sideDrag);
        }

        void drift(const InstancedScene& scene, Body& body, vec2 origin, vec2 axis, float a, float b,
                   float keel, float dt, bool pilot)
        {
            const vec2 flow = scene.interaction.current;
            if (!pilot)
                body.yawRate = 0.f;
            if (dt <= 0.f || (!pilot && flow == vec2(0.f) && body.speed == vec2(0.f)))
                return;

            const auto navigable = [&](vec2 center, vec2 right, vec2& normal)
            {
                const vec2 u = a * right, v = b * vec2(-right.y, right.x);
                float highest = keel;
                bool clear = true;
                normal = {};
                for (const vec2 d : {vec2(0.f), u, -u, v, -v})
                {
                    vec2 slope;
                    const auto bed = scene.lakeBed(center + d, &slope);
                    if (!bed)
                    {
                        normal = {};
                        return false;
                    }
                    if (*bed >= highest)
                    {
                        highest = *bed;
                        normal = slope;
                        clear = false;
                    }
                }
                return clear;
            };

            bool blocked = false;
            const int steps = std::max(1, int(std::ceil(dt * 120.f)));
            const float step = dt / steps;
            for (int i = 0; i < steps; ++i)
            {
                const vec2 right = turn(axis, body.heading);
                const float previousRate = body.yawRate;
                vec2 travel = advance(body, flow, right, step, pilot);
                const vec2 position = origin + body.offset;
                const float angle = .5f * (previousRate + body.yawRate) * step;
                vec2 normal;
                // Validate the rotated footprint as well as translation.
                // A blocked turn must still allow backing away from shore.
                if (angle != 0.f)
                {
                    if (navigable(position + travel, turn(right, angle), normal))
                    {
                        body.heading = std::remainder(body.heading + angle, glm::two_pi<float>());
                        body.offset += travel;
                        continue;
                    }
                    blocked = true;
                    body.yawRate = 0.f;
                }
                if (!navigable(position + travel, right, normal))
                {
                    blocked = true;
                    // Discard the uphill velocity, then recheck the slide at
                    // corners and page boundaries before accepting it.
                    const float n2 = dot(normal, normal);
                    if (n2 > 1e-8f && dot(travel, normal) > 0.f)
                    {
                        travel -= normal * (dot(travel, normal) / n2);
                        body.speed -= normal * (std::max(0.f, dot(body.speed, normal)) / n2);
                    }
                    else
                        travel = {};
                    if (dot(travel, travel) < 1e-14f || !navigable(position + travel, right, normal))
                    {
                        body.speed = {};
                        break;
                    }
                }
                body.offset += travel;
            }
            if (length(body.speed) < .00001f)
                body.speed = {};
            if (blocked)
            {
                ++atBank;
                ++bankContacts;
            }
        }

        mat4 pose(InstancedScene& scene, Body& body, float time, float dt, bool pilot)
        {
            const auto& node = scene.graph[body.node];
            const auto parent = node.parent ? scene.pendingWorld(*node.parent) : mat4(1.f);
            const mat4 world = parent * body.rest;
            const vec3 center(world * vec4(body.box.center, 1.f));
            const vec2 origin(center.x, center.z);
            auto& hull = scene.interaction.hulls[body.object];
            hull = InstancedScene::WaterInteraction::Hull{body.box, origin + body.offset};
            const float level = scene.groundShading.water.x;
            const float half = Math::Frustum::ProjectedRadius(body.box, vec3(transpose(world)[1]));
            const float draft = 2.f * half * settings.draft;
            const auto bed = scene.lakeBed(hull->course);
            if (!bed || *bed >= level || half <= .0001f || center.y - half > level + .025f)
            {
                body.active = false;
                body.speed = {};
                body.yawRate = 0.f;
                if (body.offset == vec2(0.f) && body.heading == 0.f)
                    return body.rest;
                const auto shifted = translate(mat4(1.f), center + vec3(body.offset.x, 0.f, body.offset.y));
                return inverse(parent) * rotate(shifted, -body.heading, vec3(0.f, 1.f, 0.f)) *
                       translate(mat4(1.f), -center) * world;
            }

            // Probe the footprint along the two horizontal hull axes.
            vec2 axis(world[0].x, world[0].z);
            axis = length(axis) > .0001f ? normalize(axis) : vec2(1.f, 0.f);
            vec2 side(-axis.y, axis.x);
            const auto reach = [&](vec2 direction)
            {
                const auto local = transpose(mat3(world)) * vec3(direction.x, 0.f, direction.y);
                return std::max(.015f, .72f * Math::Frustum::ProjectedRadius(body.box, local));
            };
            const float a = reach(axis), b = reach(side);
            const float elapsed = std::clamp(dt, 0.f, .1f);
            drift(scene, body, origin, axis, a, b, level - draft, elapsed, pilot);
            axis = turn(axis, body.heading);
            side = vec2(-axis.y, axis.x);
            const vec2 xz = origin + body.offset;
            hull->course = xz;
            float floor = scene.lakeBed(xz).value_or(*bed);
            const auto probe = [&](vec2 p)
            {
                floor = std::max(floor, scene.lakeBed(p).value_or(*bed));
                return elevation(scene, p, time) * settings.response;
            };
            const float right = probe(xz + a * axis), left = probe(xz - a * axis);
            const float fore = probe(xz + b * side), aft = probe(xz - b * side);
            const vec2 slope = axis * ((right - left) / (2.f * a)) + side * ((fore - aft) / (2.f * b));
            const float mean = (right + left + fore + aft) * .25f;
            const float clearance = level - draft - floor;
            const float freedom = glm::smoothstep(0.f, .025f, clearance);
            const vec2 tilt = slope * (freedom / std::max(1.f, length(slope) / .25f));
            const vec3 target(std::max(floor, level - draft + mean * freedom), tilt);
            if (clearance <= 0.f)
                ++grounded;
            else
                ++afloat;

            // Damped heave, pitch and roll. Bound the substep even after a
            // breakpoint. A camera cut alone does not reset physical motion.
            if (!body.active)
            {
                body.state = target;
                body.velocity = {};
                body.active = true;
            }
            const int steps = std::max(1, int(std::ceil(elapsed * 120.f)));
            const float step = elapsed / steps;
            const vec3 omega(11.f, 8.f, 8.f);
            for (int i = 0; i < steps; ++i)
            {
                body.velocity += step * omega * (omega * (target - body.state) - 1.45f * body.velocity);
                body.state += step * body.velocity;
            }
            if (body.state.x < floor)
            {
                body.state.x = floor;
                body.velocity.x = std::max(0.f, body.velocity.x);
            }

            const vec3 pivot(center.x, center.y - half + draft, center.z);
            const vec3 position(xz.x, body.state.x + draft, xz.y);
            const vec3 rotationAxis(-body.state.z, 0.f, body.state.y);
            const float gradient = length(rotationAxis);
            const float angle = std::atan(gradient);
            mat4 motion = translate(mat4(1.f), position);
            if (gradient > .00001f)
                motion = rotate(motion, angle, rotationAxis / gradient);
            if (body.heading != 0.f)
                motion = rotate(motion, -body.heading, vec3(0.f, 1.f, 0.f));
            peakTilt = std::max(peakTilt, glm::degrees(angle));
            peakHeave = std::max(peakHeave, std::abs(body.state.x - std::max(floor, level - draft)));
            return inverse(parent) * translate(motion, -pivot) * world;
        }

        void update(InstancedScene& scene, float time, float dt)
        {
            auto& water = scene.interaction;
            water.advect(std::clamp(dt, 0.f, .1f));
            if (water.objects.empty() || (!settings.enabled && bodies.empty()))
                return;
            if (bodies.empty() || !settings.enabled)
            {
                for (auto& track : water.objects)
                    track.valid = false;
            }
            if (bodies.empty())
            {
                prepare(scene);
                water.hulls.resize(water.objects.size());
            }
            afloat = grounded = atBank = 0;
            for (size_t i = 0; i < bodies.size(); ++i)
            {
                auto& body = bodies[i];
                const bool pilot = settings.steering && i == size_t(settings.boat);
                // Retain edits without integrating last frame's tilt.
                const auto& local = scene.graph[body.node].local;
                if (local != body.applied)
                    body.rest = local;
                body.applied = settings.enabled ? pose(scene, body, time, dt, pilot) : body.rest;
                if (body.applied != scene.graph[body.node].local)
                    scene.graph.setLocal(body.node, body.applied);
            }
            if (!settings.enabled)
            {
                water.hulls.clear();
                bodies.clear();
                peakTilt = peakHeave = 0.f;
                bankContacts = 0;
            }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial

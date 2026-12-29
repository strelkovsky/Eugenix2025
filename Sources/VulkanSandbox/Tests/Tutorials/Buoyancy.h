#pragma once

#include "HullCollision.h"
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
            bool collisions{};
            float restitution = .35f;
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

            // Rebuilt from the unrocked scene transform once per frame.
            mat4 parent{1.f}, world{1.f};
            vec3 center{};
            vec2 axis{}, extent{};
            float height{}, keel{}, floorHeight{};
            bool wet{}, visible{}, blocked{}, impact{}, depthKnown{};

            Hulls::Box footprint() const
            {
                return {vec2(center.x, center.z) + offset, turn(axis, heading), extent};
            }

            // Equal density and draft per unit area. Use the planar inertia
            // of a rectangular plate about its centre of mass.
            float inverseMass() const { return 1.f / (4.f * extent.x * extent.y); }

            Hulls::Participant participant(vec2 arm, float weight)
            {
                return {speed, yawRate, arm, weight, 3.f * weight / dot(extent, extent)};
            }
        };
        std::vector<Body> bodies;
        uint32_t afloat{}, grounded{}, atBank{}, bankContacts{};
        float peakTilt{}, peakHeave{};
        std::vector<size_t> candidates;
        uint32_t impacts{};
        float peakClosing{};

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

        float throttle() const { return keyboard.x != 0.f ? keyboard.x : settings.throttle; }
        float rudder() const { return keyboard.y != 0.f ? keyboard.y : settings.rudder; }
        float fullSpeed() const { return std::min(1.5f, .9f / settings.drag); }
        float cruise() const { return throttle() * fullSpeed(); }

        void runEngine(InstancedScene& scene, float dt) const
        {
            auto& water = scene.interaction;
            auto& wash = water.engine;
            if (!wash.advance(dt, water.current) || !settings.steering || size_t(settings.boat) >= bodies.size() ||
                std::abs(throttle()) < .001f || (wash.strength == 0.f && wash.spray == 0.f))
                return;

            const auto& boat = bodies[settings.boat];
            if (!boat.visible || !boat.wet)
                return;

            // The propeller stays at the physical stern even in reverse.
            // A grounded keel or a dry propeller cannot generate a jet.
            const auto box = boat.footprint();
            const auto aft = Hulls::perpendicular(box.right);
            const auto stern = box.center + aft * box.half.y;
            vec2 normal;
            const auto bed = scene.lakeBed(stern);
            if (!bed || *bed >= scene.groundShading.water.x || !navigable(scene, box, boat.keel, normal))
                return;

            const float surge = dot(boat.speed - water.current, -aft);
            wash.emit(stern, box.right, box.half.x, throttle(), rudder(), cruise(), surge, boat.yawRate);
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
                if (settings.collisions)
                    body.yawRate *= std::exp(-2.f * dt);
                else
                    body.yawRate = 0.f;
                body.speed -= relative * gain;
                return flow * dt + relative * (gain / settings.drag);
            }

            // LakeTenders uses local -Z for the bow. Bound top speed when
            // experimenting with very low water resistance.
            const vec2 forward(right.y, -right.x);
            const float targetSpeed = cruise();
            const float surge = dot(relative, forward);
            const float sway = dot(relative, right);
            const float lateral = -std::expm1(-settings.sideDrag * dt);
            const float change = (targetSpeed - surge) * gain;
            body.speed += forward * change - right * (sway * lateral);

            // The rudder loses authority at rest and reverses when backing.
            const float through = surge + .5f * change;
            const float target = rudder() * std::clamp(through * 3.5f, -2.f, 2.f);
            body.yawRate += (target - body.yawRate) * -std::expm1(-6.f * dt);
            return flow * dt + forward * (targetSpeed * dt - change / settings.drag)
                 + right * (sway * lateral / settings.sideDrag);
        }

        static bool navigable(const InstancedScene& scene, const Hulls::Box& box, float keel, vec2& normal)
        {
            const vec2 reach = .72f * box.half;
            const vec2 u = reach.x * box.right, v = reach.y * Hulls::perpendicular(box.right);
            float highest = keel;
            bool clear = true;
            normal = {};
            for (const vec2 d : {vec2(0.f), u, -u, v, -v})
            {
                vec2 slope;
                const auto bed = scene.lakeBed(box.center + d, &slope);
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
        }

        void drift(const InstancedScene& scene, Body& body, float step, bool pilot)
        {
            const vec2 flow = scene.interaction.current;
            if (!pilot && !settings.collisions)
                body.yawRate = 0.f;
            if (!pilot && flow == vec2(0.f) && body.speed == vec2(0.f) && body.yawRate == 0.f)
                return;

            const auto box = body.footprint();
            const vec2 right = box.right;
            const float previousRate = body.yawRate;
            vec2 travel = advance(body, flow, right, step, pilot);
            const vec2 position = box.center;
            const float angle = .5f * (previousRate + body.yawRate) * step;
            vec2 normal;
            const auto clear = [&](vec2 center, vec2 axis)
            {
                return navigable(scene, {center, axis, box.half}, body.keel, normal);
            };
            // Validate the rotated footprint as well as translation.
            // A blocked turn must still allow backing away from shore.
            if (angle != 0.f)
            {
                if (clear(position + travel, turn(right, angle)))
                {
                    body.heading = std::remainder(body.heading + angle, glm::two_pi<float>());
                    body.offset += travel;
                    return;
                }
                body.blocked = true;
                body.yawRate = 0.f;
            }
            if (!clear(position + travel, right))
            {
                body.blocked = true;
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
                if (dot(travel, travel) < 1e-14f || !clear(position + travel, right))
                {
                    body.speed = {};
                    return;
                }
            }
            body.offset += travel;
        }

        bool collide(InstancedScene& scene, Body& a, Body& b)
        {
            const auto x = a.footprint(), y = b.footprint();
            const auto hit = Hulls::intersect(x, y);
            if (!hit)
                return false;

            // Grounded hulls and hulls pinned to a bank cannot accept their
            // share of the separation. Recheck the other hull at full travel.
            const auto movable = [&](Body& body, Hulls::Box box, vec2 delta)
            {
                vec2 normal;
                if (!navigable(scene, box, body.keel, normal))
                    return false;
                box.center += delta;
                return navigable(scene, box, body.keel, normal);
            };
            const vec2 gap = hit->normal * (hit->depth + 1e-6f);
            float ma = a.inverseMass(), mb = b.inverseMass();
            const float total = ma + mb;
            if (!movable(a, x, -gap * (ma / total)))
                ma = 0.f;
            if (!movable(b, y, gap * (mb / total)))
                mb = 0.f;
            if ((ma == 0.f && mb == 0.f) || (ma == 0.f && !movable(b, y, gap)) ||
                (mb == 0.f && !movable(a, x, -gap)))
                return false;

            a.offset -= gap * (ma / (ma + mb));
            b.offset += gap * (mb / (ma + mb));
            const float closing = Hulls::resolve(a.participant(hit->point - x.center, ma),
                                                 b.participant(hit->point - y.center, mb),
                                                 hit->normal, settings.restitution);
            if (closing > .09f)
            {
                a.impact = b.impact = true;
                ++impacts;
                peakClosing = std::max(peakClosing, closing);
                auto& water = scene.interaction;
                if (water.collisionCount < water.collisions.size())
                    water.collisions[water.collisionCount++] = vec3(hit->point, std::min(1.5f, .4f + 2.f * closing));
            }
            return true;
        }

        void contacts(InstancedScene& scene)
        {
            // Sweep bounding circles on X. Re-sort after corrections so a
            // push into a third boat can propagate within the same substep.
            const auto lower = [&](size_t i)
            {
                const auto& b = bodies[i];
                return b.center.x + b.offset.x - length(b.extent);
            };
            for (int pass = 0; pass < 4; ++pass)
            {
                std::sort(candidates.begin(), candidates.end(), [&](size_t a, size_t b)
                {
                    const float x = lower(a), y = lower(b);
                    return x == y ? a < b : x < y;
                });
                bool changed = false;
                for (size_t i = 0; i < candidates.size(); ++i)
                {
                    auto& a = bodies[candidates[i]];
                    const float radius = length(a.extent);
                    for (size_t j = i + 1; j < candidates.size(); ++j)
                    {
                        if (lower(candidates[j]) > a.center.x + a.offset.x + radius)
                            break;
                        auto& b = bodies[candidates[j]];
                        if (std::abs(a.center.z + a.offset.y - b.center.z - b.offset.y) <= radius + length(b.extent))
                            changed |= collide(scene, a, b);
                    }
                }
                if (!changed)
                    break;
            }
        }

        void beginFrame(const InstancedScene& scene, Body& body) const
        {
            const auto& node = scene.graph[body.node];
            if (node.local != body.applied)
                body.rest = node.local;
            body.parent = node.parent ? scene.pendingWorld(*node.parent) : mat4(1.f);
            body.world = body.parent * body.rest;
            body.center = vec3(body.world * vec4(body.box.center, 1.f));
            body.height = Math::Frustum::ProjectedRadius(body.box, vec3(transpose(body.world)[1]));
            const float level = scene.groundShading.water.x;
            body.keel = level - 2.f * body.height * settings.draft;
            const auto bed = scene.lakeBed(vec2(body.center.x, body.center.z) + body.offset);
            body.wet = bed && *bed < level && body.height > .0001f && body.center.y - body.height <= level + .025f;
            body.blocked = body.impact = false;
            body.visible = node.visible;
            for (auto parent = node.parent; parent && body.visible; parent = scene.graph[*parent].parent)
                body.visible = scene.graph[*parent].visible;

            const vec2 axis(body.world[0].x, body.world[0].z);
            body.axis = length(axis) > .0001f ? normalize(axis) : vec2(1.f, 0.f);
            const auto radius = [&](vec2 direction)
            {
                const auto local = transpose(mat3(body.world)) * vec3(direction.x, 0.f, direction.y);
                return std::max(.015f / .72f, Math::Frustum::ProjectedRadius(body.box, local));
            };
            body.extent = {radius(body.axis), radius(Hulls::perpendicular(body.axis))};
        }

        mat4 pose(InstancedScene& scene, Body& body, float time, float elapsed)
        {
            const auto& parent = body.parent;
            const auto& world = body.world;
            const auto center = body.center;
            const auto box = body.footprint();
            const vec2 xz = box.center;
            scene.interaction.hulls[body.object] = InstancedScene::WaterInteraction::Hull{body.box, xz};
            if (!body.wet)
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

            if (body.blocked)
            {
                ++atBank;
                ++bankContacts;
            }
            const float level = scene.groundShading.water.x;
            const float half = body.height, draft = 2.f * half * settings.draft;
            const vec2 axis = box.right, side = Hulls::perpendicular(axis);
            const float a = .72f * box.half.x, b = .72f * box.half.y;
            const auto bed = scene.lakeBed(xz);
            body.depthKnown = bed.has_value();
            float floor = bed.value_or(body.keel);
            const auto probe = [&](vec2 p)
            {
                const auto bottom = scene.lakeBed(p);
                body.depthKnown &= bottom.has_value();
                floor = std::max(floor, bottom.value_or(floor));
                return elevation(scene, p, time) * settings.response;
            };
            const float right = probe(xz + a * axis), left = probe(xz - a * axis);
            const float fore = probe(xz + b * side), aft = probe(xz - b * side);
            const vec2 slope = axis * ((right - left) / (2.f * a)) + side * ((fore - aft) / (2.f * b));
            const float mean = (right + left + fore + aft) * .25f;
            body.floorHeight = floor;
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

        void update(InstancedScene& scene, float time, float dt, auto&& beforeStep)
        {
            auto& water = scene.interaction;
            const float elapsed = std::clamp(dt, 0.f, .1f);
            water.advect(elapsed);
            water.collisionCount = 0;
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
            candidates.clear();
            if (settings.enabled)
            {
                for (size_t i = 0; i < bodies.size(); ++i)
                {
                    auto& body = bodies[i];
                    beginFrame(scene, body);
                    if (settings.collisions && body.wet && body.visible)
                        candidates.push_back(i);
                }

                // All hulls must advance to the same instant before contact
                // detection. Publish transforms only after the last solve.
                const int steps = std::max(1, int(std::ceil(elapsed * 120.f)));
                for (int step = 0; step < steps && elapsed > 0.f; ++step)
                {
                    beforeStep(elapsed / steps);
                    for (size_t i = 0; i < bodies.size(); ++i)
                        if (bodies[i].wet)
                            drift(scene, bodies[i], elapsed / steps, settings.steering && i == size_t(settings.boat));
                    if (candidates.size() > 1)
                        contacts(scene);
                    runEngine(scene, elapsed / steps);
                }
            }

            for (auto& body : bodies)
            {
                if (length(body.speed) < .00001f)
                    body.speed = {};
                if (std::abs(body.yawRate) < .00001f)
                    body.yawRate = 0.f;
                if (!settings.enabled && scene.graph[body.node].local != body.applied)
                    body.rest = scene.graph[body.node].local;
                body.applied = settings.enabled ? pose(scene, body, time, elapsed) : body.rest;
                if (body.applied != scene.graph[body.node].local)
                    scene.graph.setLocal(body.node, body.applied);
            }
            if (!settings.enabled)
            {
                water.engine.clear();
                water.hulls.clear();
                bodies.clear();
                peakTilt = peakHeave = 0.f;
                bankContacts = impacts = water.collisionSplashes = 0;
                peakClosing = 0.f;
            }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial

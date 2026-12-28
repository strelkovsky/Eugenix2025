#pragma once

#include "Engine/Math/Projection.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>

namespace Eugenix::Sandbox::Range
{
    using glm::vec2;
    using glm::vec3;
    using glm::vec4;

    constexpr int lanes = 5, waves = 3;
    constexpr float radius = .72f;
    enum Material { Panel, Floor, Light, Hazard, Target, Cleared, Mark, Spark, Ceiling };

    // std140 layout shared by both backends. Extents are half sizes in metres.
    struct Box
    {
        vec4 center, extent, tint;
        Material material() const { return Material(int(center.w)); }
    };
    struct Frame
    {
        glm::mat4 vp{1};
        vec4 eye{}, flash{};
        std::array<Box, 224> boxes{};
    };
    static_assert(sizeof(Box) == 48 && sizeof(Frame) == 96 + 224 * 48);

    struct Hit
    {
        int object{-1};
        float distance{100};
        vec3 point{}, normal{};
    };

    inline void intersect(Hit& hit, int index, const Box& box, vec3 origin, vec3 dir)
    {
        const vec3 center(box.center), half(box.extent);
        float nearT = 0, farT = hit.distance;
        vec3 normal{};
        for (int i = 0; i < 3; ++i)
        {
            const float p = center[i] - origin[i];
            if (std::abs(dir[i]) < 1e-6f)
            {
                if (std::abs(p) > half[i]) return;
                continue;
            }
            const float mid = p / dir[i], span = half[i] / std::abs(dir[i]);
            if (mid - span > nearT)
            {
                nearT = mid - span;
                normal = {};
                normal[i] = dir[i] > 0 ? -1.f : 1.f;
            }
            farT = std::min(farT, mid + span);
            if (nearT > farT) return;
        }
        if (nearT <= 0 || nearT >= hit.distance) return;
        const vec3 point = origin + dir * nearT;
        if ((box.material() == Target || box.material() == Cleared) &&
            (normal.z != 1 || glm::length(vec2(point - center)) > radius)) return;
        hit = {index, nearT, point, normal};
    }

    class Game
    {
        struct Impact
        {
            int object{-1};
            vec3 local{}, normal{};
            float age{};
        };
        struct Particle
        {
            vec3 pos{}, velocity{};
            float life{};
        };
        std::array<Impact, 24> marks{};
        std::array<Particle, 48> sparks{};
        int solids{}, nextSpark{};
        float time{}, transition{}, yaw{}, pitch{-.035f}, accumulator{};
        vec3 eye{0, 2.45f, 7};
        std::array<bool, lanes> cleared{};
        std::array<int, lanes> plates{};

        void add(vec3 p, vec3 half, vec3 rgb, Material kind = Panel, float detail = 0)
        {
            assert(count < int(frame.boxes.size()));
            frame.boxes[count++] = {{p, float(kind)}, {half, detail}, {rgb, 1}};
        }

        void buildRoom()
        {
            count = 0;
            const vec3 steel{.18f,.24f,.29f}, white{.76f,.81f,.81f}, dark{.075f,.105f,.145f};
            const vec3 ice{.49f,.95f,1}, orange{1,.32f,.065f};
            add({0,-.1f,0}, {8,.1f,10}, steel, Floor);
            add({0,7.1f,0}, {8,.1f,10}, dark, Ceiling);
            for (float side : {-1.f,1.f})
            {
                add({0,3.5f,side*10.1f}, {8,3.5f,.1f}, steel);
                add({side*8.1f,3.5f,0}, {.1f,3.5f,10}, white);
                add({side*7.9f,.62f,0}, {.12f,.62f,10}, dark);
                add({side*7.77f,1.26f,0}, {.04f,.035f,10}, ice, Light);
                for (int z = -8; z <= 8; z += 4)
                {
                    add({side*7.75f,3.5f,float(z)}, {.26f,3.5f,.27f}, steel);
                    add({side*7.47f,3.5f,float(z)}, {.03f,1.8f,.065f}, ice, Light);
                }
                add({side*4.9f,6.76f,0}, {.37f,.24f,10}, steel);
                add({side*4.9f,6.5f,0}, {.19f,.03f,10}, {1,.96f,.83f}, Light);
            }
            add({0,3.2f,-9.86f}, {8,.95f,.15f}, dark);
            add({0,5.88f,-9.78f}, {8,.045f,.2f}, ice, Light);
            add({0,.42f,-9.8f}, {8,.42f,.22f}, dark);
            add({0,.89f,-9.8f}, {8,.07f,.22f}, orange, Hazard);
            for (int i = 0; i <= lanes; ++i)
                add({(i-2.5f)*2.65f,3.5f,-9.55f}, {.11f,3.5f,.34f}, steel);
            for (int i = 0; i < lanes; ++i)
            {
                const float track = (i-2)*2.65f, z = -3.f - (i%2)*2.2f - (i==2 ? 3.8f : 0.f);
                const float phase = time * (.75f + wave*.42f) + i*2.7f;
                const float x = track + (wave == 1 ? 0.f : .53f*std::sin(phase));
                const float y = 2.35f + (i%2)*1.12f + (i==2 ? .52f : 0.f) +
                                (wave == 3 ? .85f : .28f)*std::sin(phase*.81f);
                const vec3 glow = cleared[i] ? vec3{.13f,1,.76f} : orange;
                add({track,6.15f,z}, {1.26f,.13f,.19f}, steel);
                add({x,5.97f,z}, {.35f,.07f,.21f}, glow, Light);
                add({x,(y+5.9f)*.5f,z}, {.05f,(5.9f-y)*.5f,.05f}, dark);
                add({x,y+.72f,z}, {.21f,.1f,.12f}, steel);
                plates[i] = count;
                add({x,y,z+.13f}, {radius,radius,.025f}, glow, cleared[i] ? Cleared : Target);
                add({track,.14f,z}, {1.12f,.14f,.53f}, dark);
                add({track,.29f,z}, {.84f,.015f,.04f}, glow, Light);
            }
            solids = count;
        }

        void emit(const Hit& hit)
        {
            const vec3 n = hit.normal;
            const vec3 t = glm::normalize(glm::cross(n, std::abs(n.y) < .9f ? vec3{0,1,0} : vec3{1,0,0}));
            for (int i = 0; i < 16; ++i)
            {
                const float a = i*2.4f + shots, speed = 1.3f + (i*7%11)*.27f;
                sparks[nextSpark] = {hit.point + n*.02f,
                    (t*std::cos(a) + glm::cross(n,t)*std::sin(a))*speed + n*(1.f + i%4), .22f+.017f*i};
                nextSpark = (nextSpark+1)%int(sparks.size());
            }
        }

      public:
        Frame frame;
        int count{}, shots{}, hits{}, score{}, wave{1};
        float elapsed{}, feedback{};
        bool paused{}, finished{}, bullseye{}, lastHit{};

        Game() { buildRoom(); }
        vec3 target(int i) const { return vec3(frame.boxes[plates[i]].center); }
        vec3 forward() const
        {
            return {std::sin(yaw)*std::cos(pitch), std::sin(pitch), -std::cos(yaw)*std::cos(pitch)};
        }
        vec3 right() const { return {std::cos(yaw),0,std::sin(yaw)}; }
        vec3 ray(vec2 ndc, float aspect) const
        {
            const vec3 f = forward();
            return glm::normalize(f + .5f*(right()*ndc.x*aspect + glm::cross(right(),f)*ndc.y));
        }
        Hit trace(vec3 dir) const
        {
            Hit result;
            for (int i = 0; i < solids; ++i)
                intersect(result, i, frame.boxes[i], eye, dir);
            return result;
        }

        void fire(vec3 dir)
        {
            if (paused || finished || transition > 0) return;
            const auto hit = trace(dir);
            ++shots;
            feedback = .21f;
            lastHit = bullseye = false;
            if (hit.object < 0) return;
            const auto& box = frame.boxes[hit.object];
            const vec3 local = hit.point - vec3(box.center);
            marks[(shots-1)%marks.size()] = {hit.object, local, hit.normal, 0};
            emit(hit);
            if (box.material() != Target) return;
            const auto lane = std::find(plates.begin(), plates.end(), hit.object);
            cleared[lane - plates.begin()] = true;
            frame.boxes[hit.object].center.w = float(Cleared);
            lastHit = true;
            bullseye = glm::length(vec2(local)) < radius*.26f;
            score += bullseye ? 150 : 100;
            if (++hits % lanes == 0)
            {
                if (wave == waves) finished = true;
                else transition = .95f;
            }
        }

        void update(float dt, vec2 move = {}, vec2 look = {})
        {
            if (paused) return;
            dt = std::clamp(dt, 0.f, .1f);
            feedback = std::max(0.f, feedback-dt);
            if (!finished)
            {
                time += dt;
                if (shots) elapsed += dt;
                yaw += look.x;
                pitch = std::clamp(pitch+look.y, -1.4f, 1.4f);
                const vec3 r = right();
                eye += (r*move.x + vec3{r.z,0,-r.x}*move.y)*(dt*4.5f/std::max(1.f,glm::length(move)));
                eye = glm::clamp(eye, vec3{-7,1,1}, vec3{7,3,9});
                if (transition > 0 && (transition -= dt) <= 0)
                {
                    ++wave;
                    cleared.fill(false);
                    for (auto& m : marks)
                        if (std::find(plates.begin(), plates.end(), m.object) != plates.end()) m = {};
                }
                buildRoom();
            }
            for (auto& m : marks) m.age += dt;
            constexpr float step = 1.f/120;
            accumulator += dt;
            while (accumulator >= step)
            {
                for (auto& s : sparks)
                    if (s.life > 0)
                    {
                        s.velocity.y -= 12*step;
                        s.pos += s.velocity*step;
                        s.life -= step;
                        if (s.pos.y < .015f) { s.pos.y = .015f; s.velocity.y *= -.45f; }
                    }
                accumulator -= step;
            }
        }

        void prepare(float aspect)
        {
            const float fov = 2.f*std::atan(.5f);
            frame.vp = Math::PerspectiveNO(fov,aspect,.05f,55.f) *
                       glm::lookAtRH(eye,eye+forward(),vec3{0,1,0});
            frame.eye = {eye,time};
            frame.flash = {};
            count = solids;
            for (const auto& m : marks)
                if (m.object >= 0)
                {
                    const vec3 p = vec3(frame.boxes[m.object].center)+m.local+m.normal*.004f;
                    add(p, vec3(.067f) - glm::abs(m.normal)*.066f, {.04f,.05f,.06f}, Mark, m.age);
                    if (m.age < .18f) frame.flash = {p+m.normal*.18f, 1.f-m.age/.18f};
                }
            for (const auto& s : sparks)
                if (s.life > 0) add(s.pos, vec3(.009f)+glm::abs(s.velocity)*.006f, {1,.66f,.18f}, Spark);
        }
    };
} // namespace Eugenix::Sandbox::Range

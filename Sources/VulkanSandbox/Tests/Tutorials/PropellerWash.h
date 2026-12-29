#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace Eugenix::Vulkan::Tutorial
{
    // One active engine, shared by the selectable boats. Each packet
    // retains its own direction when the pilot turns or changes boats.
    struct PropellerWash
    {
        struct Packet
        {
            glm::vec4 source{}; // Advected XZ, age in seconds, shaft load.
            glm::vec4 jet{};    // Exhaust direction XZ, radius, signed turn.
            bool operator==(const Packet&) const = default;
        };
        static_assert(sizeof(Packet) == 32);

        static constexpr uint32_t capacity = 12;
        static constexpr float interval = .05f;
        static constexpr float lifetime = capacity * interval;

        float strength = 1.f, spray = 1.f;
        std::array<Packet, capacity> packets{};
        std::array<glm::vec2, capacity> launch{}; // Airborne drops leave the water frame.
        uint32_t count{}, emitted{};
        float delay{};

        // Called once per physics substep (at most 1/120 s). Integrate
        // exponentially slowing jets in the moving frame of the water.
        bool advance(float dt, glm::vec2 current)
        {
            const float distance = -std::expm1(-3.f * dt) / 3.f;
            for (uint32_t i = 0; i < count; ++i)
            {
                auto& p = packets[i];
                const float speed = .95f * std::sqrt(p.source.w) * std::exp(-3.f * p.source.z);
                const auto shift = current * dt + glm::vec2(p.jet) * (distance * speed);
                p.source += glm::vec4(shift, dt, 0.f);
            }
            while (count && packets[count - 1].source.z >= lifetime)
                --count;

            const bool due = delay <= 1e-6f;
            if (due)
                delay += interval;
            delay -= dt;
            return due;
        }

        void emit(glm::vec2 stern, glm::vec2 right, float beam, float throttle, float rudder,
                  float cruise, float surge, float yawRate)
        {
            if (std::abs(throttle) < .001f || (strength == 0.f && spray == 0.f))
                return;

            // More aeration under acceleration and when braking in reverse.
            const float slip = std::min(1.f, std::abs(cruise - surge) / .5f);
            const float power = std::abs(throttle) * (.7f + .65f * slip);
            const glm::vec2 aft(-right.y, right.x);
            const auto direction = glm::normalize(aft + right * (.36f * rudder)) * std::copysign(1.f, throttle);
            const float turn = std::clamp(2.f * yawRate * std::abs(surge), -1.f, 1.f);

            count = std::min(capacity, count + 1);
            std::move_backward(packets.begin(), packets.begin() + count - 1, packets.begin() + count);
            std::move_backward(launch.begin(), launch.begin() + count - 1, launch.begin() + count);
            launch[0] = stern;
            packets[0] = {{stern, 0.f, power}, {direction, std::clamp(.45f * beam, .018f, .075f), turn}};
            ++emitted;
        }

        void clear()
        {
            count = emitted = 0;
            delay = 0.f;
        }
    };
} // namespace Eugenix::Vulkan::Tutorial

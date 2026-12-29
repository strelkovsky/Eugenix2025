#pragma once

#include "HullCollision.h"

namespace Eugenix::Vulkan::Tutorial::Hulls
{
    inline vec2 turn(vec2 axis, float angle)
    {
        const float c = std::cos(angle), s = std::sin(angle);
        return {c * axis.x - s * axis.y, s * axis.x + c * axis.y};
    }

    // Shared by real substeps and local navigation forecasts. Integrate the
    // surge and sway at a fixed heading, then turn using the mean yaw rate.
    struct Drive
    {
        static constexpr float steering = 3.5f, maxYaw = 2.f;
        float drag, sideDrag;
        float fullSpeed() const { return std::min(1.5f, .9f / drag); }

        vec2 advance(vec2& speed, float& yawRate, vec2 flow, vec2 right, float dt, vec2 command) const
        {
            const vec2 relative = speed - flow;
            const float gain = -std::expm1(-drag * dt);
            const vec2 forward(right.y, -right.x);
            const float targetSpeed = command.x * fullSpeed();
            const float surge = dot(relative, forward);
            const float sway = dot(relative, right);
            const float lateral = -std::expm1(-sideDrag * dt);
            const float change = (targetSpeed - surge) * gain;
            speed += forward * change - right * (sway * lateral);

            // The rudder loses authority at rest and reverses when backing.
            const float through = surge + .5f * change;
            const float target = command.y * std::clamp(through * steering, -maxYaw, maxYaw);
            yawRate += (target - yawRate) * -std::expm1(-6.f * dt);
            return flow * dt + forward * (targetSpeed * dt - change / drag)
                 + right * (sway * lateral / sideDrag);
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Hulls

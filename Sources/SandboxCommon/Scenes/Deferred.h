#pragma once

#include "Object.h"
#include "SceneMesh.h"
#include "Engine/Render/RenderQueue.h"

#include <algorithm>
#include <cmath>

namespace Eugenix::Sandbox::Scenes
{
    inline auto DeferredScene(float angle, float orangeAngle)
    {
        return std::array{Box({0, -1.35f, 0}, {4, 0.12f, 3.2f}, {0.52f, 0.65f, 0.47f}),
                          Box({-1.3f, -0.2f, 0}, glm::vec3(0.85f), {0.35f, 0.65f, 0.90f}, angle),
                          Box({1.25f, -0.4f, -1}, {0.65f, 1, 0.65f}, {0.95f, 0.52f, 0.25f}, orangeAngle),
                          Box({0.3f, -0.65f, 1.3f}, glm::vec3(0.55f), {0.72f, 0.40f, 0.78f}, angle * 0.5f)};
    }

    inline void QueueDeferredScene(Render::RenderQueue& queue, glm::vec3 eye, float angle, float orangeAngle,
                                   const Render::QueueFrustum& frustum = {})
    {
        const auto objects = DeferredScene(angle, orangeAngle);
        queue.Begin(eye, objects.size(), Render::QueueSubmission::Direct, frustum);

        // One cube mesh and checker material, with a different tint per instance.
        const auto& bounds = DeferredCube().bounds;
        for (const auto& object : objects)
            SubmitMesh(queue, {.model = object.model, .color = glm::vec4(object.color, 1.0f)}, bounds);
    }

    struct PointLight
    {
        glm::vec3 position;
        glm::vec3 color;
        float intensity;
        glm::mat4 volume;
    };

    inline auto DeferredLights(float time)
    {
        const auto light = [time](glm::vec3 position, glm::vec3 color, float phase)
        {
            position.x += 0.4f * std::sin(time + phase);

            // Match the attenuation in the point light shader at the edge of the volume.
            constexpr float intensity = 1.5f, threshold = 0.06f, linear = 0.35f, quadratic = 0.44f;
            const float maxColor = std::max(color.x, std::max(color.y, color.z));
            const float radius =
                (-linear +
                 std::sqrt(linear * linear - 4.0f * quadratic * (1.0f - maxColor * intensity / threshold))) /
                (2.0f * quadratic);
            const auto volume = glm::scale(glm::translate(glm::mat4(1), position), glm::vec3(radius));
            return PointLight{position, color, intensity, volume};
        };

        return std::array{light({-2.0f, 1.1f, 1.0f}, {1.0f, 0.14f, 0.08f}, 0.0f),
                          light({2.1f, 1.0f, 0.4f}, {0.08f, 0.35f, 1.0f}, 2.0f),
                          light({0.0f, 1.6f, -2.0f}, {0.15f, 1.0f, 0.25f}, 4.0f)};
    }
} // namespace Eugenix::Sandbox::Scenes

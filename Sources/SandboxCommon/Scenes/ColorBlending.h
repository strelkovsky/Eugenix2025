#pragma once

#include "LitCubes.h"
#include "Engine/Render/RenderQueue.h"
#include "SandboxCommon/Lighting/Light.h"

#include <span>

namespace Eugenix::Sandbox::Scenes::Blending
{
    enum PipelineId : uint32_t
    {
        Lit,
        Unlit,
        Alpha
    };
    enum MaterialId : uint32_t
    {
        Container,
        Suit,
        Metal,
        Lamp,
        Window
    };
    enum MeshId : uint32_t
    {
        Cube,
        Nanosuit,
        Floor,
        Pane
    };

    // The original lesson measures distance to the left edge of each window.
    inline const std::array<glm::vec3, 5> windows = {glm::vec3(-1.5f, 0, -0.48f), glm::vec3(1.5f, 0, 0.51f),
                                                     glm::vec3(0, 0, 0.7f), glm::vec3(-0.3f, 0, -2.3f),
                                                     glm::vec3(0.5f, 0, -0.6f)};

    inline void BuildQueue(Render::RenderQueue& queue, glm::vec3 eye, float time,
                           std::span<const Light> lights)
    {
        using Render::RenderLayer;
        queue.Begin(eye, cubePositions.size() + 2 + lights.size() + windows.size());

        for (std::size_t i = 0; i < cubePositions.size(); ++i)
            queue.Submit({RenderLayer::Opaque, Lit, Container, Cube, CubeModel(i, time)});

        queue.Submit({.pipeline = Lit,
                      .material = Suit,
                      .mesh = Nanosuit,
                      .model = glm::scale(glm::mat4(1), glm::vec3(0.1f)),
                      .batchable = false});
        queue.Submit({RenderLayer::Opaque, Lit, Metal, Floor});

        for (const auto& light : lights)
        {
            if (light.type != LightType::Point)
                continue;
            const auto model = glm::scale(glm::translate(glm::mat4(1), light.position), glm::vec3(0.2f));
            queue.Submit({RenderLayer::Opaque, Unlit, Lamp, Cube, model, glm::vec4(light.diffuse, 1)});
        }

        for (const auto& origin : windows)
        {
            const auto center = origin + glm::vec3(0.5f, 0, 0);
            const auto model = glm::scale(glm::translate(glm::mat4(1), center), glm::vec3(0.5f));
            queue.Submit({RenderLayer::Transparent, Alpha, Window, Pane, model}, origin);
        }
    }
} // namespace Eugenix::Sandbox::Scenes::Blending

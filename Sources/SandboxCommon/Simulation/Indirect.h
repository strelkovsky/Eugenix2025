#pragma once

#include "SandboxCommon/Scenes/SceneMesh.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <glm/gtc/matrix_transform.hpp>

namespace Eugenix::Sandbox::Simulation::Indirect
{
    constexpr int gridSide = 10;
    constexpr int maxDraws = gridSide * gridSide;

    // Both draw APIs consume this five-field indexed command layout.
    struct DrawCommand
    {
        uint32_t count;
        uint32_t instanceCount;
        uint32_t firstIndex;
        int32_t baseVertex;
        uint32_t baseInstance;
    };

    static_assert(sizeof(DrawCommand) == 20);
    static_assert(offsetof(DrawCommand, firstIndex) == 8);
    static_assert(offsetof(DrawCommand, baseVertex) == 12);
    static_assert(offsetof(DrawCommand, baseInstance) == 16);

    struct alignas(16) ObjectData
    {
        glm::mat4 model;
        glm::vec4 color;
    };

    static_assert(sizeof(glm::mat4) == 64);
    static_assert(offsetof(ObjectData, color) == 64);
    static_assert(sizeof(ObjectData) == 80);

    enum MeshId : uint32_t
    {
        Cube,
        Pyramid
    };

    constexpr int32_t pyramidBase = 8;

    // A cube followed by a pyramid. Each mesh uses local indices.
    inline const std::array<glm::vec3, 13> vertices = {{{-0.5f, -0.5f, -0.5f},
                                                        {0.5f, -0.5f, -0.5f},
                                                        {0.5f, 0.5f, -0.5f},
                                                        {-0.5f, 0.5f, -0.5f},
                                                        {-0.5f, -0.5f, 0.5f},
                                                        {0.5f, -0.5f, 0.5f},
                                                        {0.5f, 0.5f, 0.5f},
                                                        {-0.5f, 0.5f, 0.5f},
                                                        {-0.6f, -0.5f, -0.6f},
                                                        {0.6f, -0.5f, -0.6f},
                                                        {0.6f, -0.5f, 0.6f},
                                                        {-0.6f, -0.5f, 0.6f},
                                                        {0.0f, 0.7f, 0.0f}}};
    inline const std::array<uint32_t, 54> indices = {{0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7, 0, 4, 7, 0, 7, 3,
                                                      1, 2, 6, 1, 6, 5, 3, 7, 6, 3, 6, 2, 0, 1, 5, 0, 5, 4,
                                                      0, 2, 1, 0, 3, 2, 0, 1, 4, 1, 2, 4, 2, 3, 4, 3, 0, 4}};

    inline ObjectData ObjectAt(int index, float time)
    {
        constexpr float center = float(gridSide - 1) * 0.5f;
        static const std::array<glm::vec4, 4> palette = {{{0.24f, 0.62f, 0.92f, 1.0f},
                                                          {0.95f, 0.51f, 0.20f, 1.0f},
                                                          {0.38f, 0.78f, 0.45f, 1.0f},
                                                          {0.77f, 0.45f, 0.80f, 1.0f}}};
        const int x = index % gridSide;
        const int z = index / gridSide;
        const float phase = time * 0.7f + float(index) * 0.17f;
        const glm::vec3 position((float(x) - center) * 1.8f, 0.25f * std::sin(phase),
                                 (float(z) - center) * 1.8f);
        const auto model = glm::translate(glm::mat4(1), position) *
                           glm::rotate(glm::mat4(1), phase * 0.5f, glm::vec3(0, 1, 0));
        return {model, palette[(x + z) % palette.size()]};
    }

    struct DrawBatch
    {
        std::array<DrawCommand, maxDraws> commands{};
        std::array<ObjectData, maxDraws> objects{};
        int count{};

        void Build(glm::vec3 eye, float time, int requested, Render::RenderQueueStats* stats = nullptr,
                   bool multiDraw = false, const Render::QueueFrustum& frustum = {})
        {
            // The slider selects the first N grid cells, not the first N sorted objects.
            const int candidates = std::clamp(requested, 0, maxDraws);
            _queue.Begin(eye, maxDraws,
                         multiDraw ? Render::QueueSubmission::MultiDraw : Render::QueueSubmission::Direct,
                         frustum);
            static const auto cube = Geometry::ComputeBounds(std::span(vertices).first<pyramidBase>());
            static const auto pyramid = Geometry::ComputeBounds(std::span(vertices).subspan<pyramidBase>());
            for (int i = 0; i < candidates; ++i)
            {
                const auto object = ObjectAt(i, time);
                const bool isCube = i % 2 == 0;
                Scenes::SubmitMesh(
                    _queue, {.mesh = isCube ? Cube : Pyramid, .model = object.model, .color = object.color},
                    isCube ? cube : pyramid);
            }

            // gl_DrawID and directObjectIndex both address the packed, sorted array.
            int slot = 0;
            for (const auto group : _queue.Batches({}, stats))
            {
                const auto command = group.front().mesh == Cube ? DrawCommand{36, 1, 0, 0, 0}
                                                                : DrawCommand{18, 1, 36, pyramidBase, 0};
                for (const auto& item : group)
                {
                    commands[slot] = command;
                    objects[slot] = {item.model, item.color};
                    ++slot;
                }
            }
            count = slot;
        }

      private:
        Render::RenderQueue _queue;
    };
} // namespace Eugenix::Sandbox::Simulation::Indirect

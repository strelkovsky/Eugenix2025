#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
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

    using Objects = std::array<ObjectData, maxDraws>;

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

    inline constexpr auto MakeCommands()
    {
        std::array<DrawCommand, maxDraws> commands{};
        for (int i = 0; i < maxDraws; ++i)
        {
            const bool pyramid = (i % 2) != 0;
            commands[i] = pyramid ? DrawCommand{18, 1, 36, 8, 0} : DrawCommand{36, 1, 0, 0, 0};
        }

        return commands;
    }

    inline void UpdateObjects(Objects& objects, float time)
    {
        const std::array<glm::vec4, 4> palette = {{{0.24f, 0.62f, 0.92f, 1.0f},
                                                   {0.95f, 0.51f, 0.20f, 1.0f},
                                                   {0.38f, 0.78f, 0.45f, 1.0f},
                                                   {0.77f, 0.45f, 0.80f, 1.0f}}};
        for (int i = 0; i < maxDraws; ++i)
        {
            constexpr float center = float(gridSide - 1) * 0.5f;
            const int x = i % gridSide;
            const int z = i / gridSide;
            const float phase = time * 0.7f + float(i) * 0.17f;
            const glm::vec3 position((float(x) - center) * 1.8f, 0.25f * std::sin(phase),
                                     (float(z) - center) * 1.8f);
            objects[i].model = glm::translate(glm::mat4(1.0f), position) *
                               glm::rotate(glm::mat4(1.0f), phase * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
            objects[i].color = palette[(x + z) % palette.size()];
        }
    }

} // namespace Eugenix::Sandbox::Simulation::Indirect

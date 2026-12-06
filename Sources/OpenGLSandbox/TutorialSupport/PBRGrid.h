#pragma once

#include <algorithm>
#include <vector>

#include "SceneDrawing.h"

namespace Eugenix::Tutorial
{
    struct PBRSphere : SceneObject
    {
        float metallic;
        float roughness;
    };

    inline std::vector<PBRSphere> MakePBRGrid(Mesh& sphere)
    {
        std::vector<PBRSphere> grid;
        grid.reserve(49);
        for (int row = 0; row < 7; ++row)
        {
            for (int column = 0; column < 7; ++column)
            {
                const glm::vec3 position((column - 3) * 2.0f, (row - 3) * 2.0f, 0);
                grid.push_back({
                    { sphere, ModelMatrix(position, glm::vec3(0.80f)) },
                    float(row) / 6.0f, std::max(float(column) / 6.0f, 0.05f)
                });
            }
        }
        return grid;
    }

    inline void DrawPBRGrid(const std::vector<PBRSphere>& grid, Render::OpenGL::ShaderProgram& program)
    {
        DrawScene(grid, [&](const PBRSphere& sphere)
        {
            program.SetUniform("model", sphere.model);
            program.SetUniform("metallic", sphere.metallic);
            program.SetUniform("roughness", sphere.roughness);
        });
    }
}

#pragma once

#include <array>

#include "SceneDrawing.h"

namespace Eugenix::Tutorial
{
    inline void DrawDeferredScene(Mesh& cube, Render::OpenGL::ShaderProgram& geometry,
        float angle, float orangeBoxAngle)
    {
        const std::array scene = {
            MakeObject(cube, { 0, -1.35f, 0 }, { 4, 0.12f, 3.2f }, { 0.52f, 0.65f, 0.47f }),
            MakeObject(cube, { -1.3f, -0.2f, 0 }, glm::vec3(0.85f), { 0.35f, 0.65f, 0.90f }, angle),
            MakeObject(cube, { 1.25f, -0.4f, -1 }, { 0.65f, 1, 0.65f }, { 0.95f, 0.52f, 0.25f }, orangeBoxAngle),
            MakeObject(cube, { 0.3f, -0.65f, 1.3f }, glm::vec3(0.55f), { 0.72f, 0.40f, 0.78f }, angle * 0.5f)
        };
        DrawScene(scene, [&](const SceneObject& object)
        {
            geometry.SetUniform("world", object.model);
            geometry.SetUniform("tint", object.color);
        });
    }
}

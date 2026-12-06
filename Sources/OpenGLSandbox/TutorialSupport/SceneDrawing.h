#pragma once

#include <glm/gtc/matrix_transform.hpp>
#include <span>

#include "SceneRenderer.h"
#include "Render/OpenGL/ShaderProgram.h"

namespace Eugenix::Tutorial
{
    inline glm::mat4 ModelMatrix(glm::vec3 position, glm::vec3 scale, float yaw = 0.0f)
    {
        auto model = glm::translate(glm::mat4(1.0f), position);
        model = glm::rotate(model, yaw, glm::vec3(0, 1, 0));
        return glm::scale(model, scale);
    }

    inline SceneObject MakeObject(Mesh& mesh, glm::vec3 position, glm::vec3 scale,
        glm::vec3 color, float yaw = 0.0f)
    {
        return { mesh, ModelMatrix(position, scale, yaw), color };
    }

    inline void DrawDepthScene(std::span<const SceneObject> objects, Render::OpenGL::ShaderProgram& program)
    {
        DrawScene(objects, [&](const SceneObject& object)
        {
            program.SetUniform("model", object.model);
        });
    }

    inline void DrawTintedScene(std::span<const SceneObject> objects, Render::OpenGL::ShaderProgram& program)
    {
        DrawScene(objects, [&](const SceneObject& object)
        {
            program.SetUniform("model", object.model);
            program.SetUniform("tint", object.color);
        });
    }
}

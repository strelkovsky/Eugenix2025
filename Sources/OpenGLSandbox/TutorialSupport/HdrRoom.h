#pragma once

#include <glm/gtc/matrix_transform.hpp>

#include "SceneRenderer.h"
#include "Render/OpenGL/ShaderProgram.h"

namespace Eugenix::Tutorial
{
    struct HdrRoomSettings
    {
        float floorAlbedo;
        float wallAlbedo;
        float lampHalfExtent;
    };

    inline Scene MakeHdrRoom(Mesh& cube, HdrRoomSettings settings)
    {
        const auto box = [&](glm::vec3 position, glm::vec3 scale, glm::vec3 color, bool emissive = false)
        {
            const auto model = glm::scale(glm::translate(glm::mat4(1.0f), position), scale);
            return SceneObject{ cube, model, color, emissive };
        };
        const glm::vec3 lampSize(settings.lampHalfExtent);
        return {
            box({ 0, -1.15f, 0 }, { 5, 0.15f, 5 }, glm::vec3(settings.floorAlbedo)),
            box({ 0, 1.2f, -4.8f }, { 5, 2.2f, 0.15f }, glm::vec3(settings.wallAlbedo)),
            box({ -4.8f, 1.2f, 0 }, { 0.15f, 2.2f, 5 }, glm::vec3(settings.wallAlbedo)),
            box({ -1.3f, -0.25f, -1 }, { 0.7f, 0.75f, 0.7f }, { 0.60f, 0.26f, 0.10f }),
            box({ 1.2f, -0.45f, 0.2f }, { 0.55f, 0.55f, 0.55f }, { 0.12f, 0.32f, 0.65f }),
            box({ -2.2f, 1.5f, 1.4f }, lampSize, { 1.0f, 0.35f, 0.18f }, true),
            box({ 2.2f, 1.7f, -1.5f }, lampSize, { 0.18f, 0.40f, 1.0f }, true),
            box({ 0.0f, 3.2f, 0.0f }, lampSize, { 1.0f, 0.90f, 0.68f }, true)
        };
    }

    inline void DrawHdrRoom(const Scene& scene, Render::OpenGL::ShaderProgram& program)
    {
        DrawScene(scene, [&](const SceneObject& object)
        {
            program.SetUniform("model", object.model);
            program.SetUniform("albedo", object.color);
            program.SetUniform("emissive", object.emissive);
        });
    }
}

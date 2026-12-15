#pragma once

#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Engine/Render/RenderQueue.h"
#include "SandboxCommon/Scenes/Object.h"
#include "SandboxCommon/Scenes/Lighting.h"

#include <span>

namespace Eugenix::Tutorial
{
    inline void DrawTintedScene(Render::OpenGL::ShaderProgram& program,
                                std::span<const Sandbox::Scenes::Object> objects, uint32_t indexCount)
    {
        for (const auto& object : objects)
        {
            program.SetUniform("model", object.model);
            program.SetUniform("tint", object.color);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, indexCount,
                                                  Render::DataType::UInt);
        }
    }

    inline void DrawDeferredScene(Render::OpenGL::ShaderProgram& program, Render::RenderQueue& queue,
                                  uint32_t indexCount, Render::RenderQueueStats& stats)
    {
        for (const auto batch : queue.Batches(stats))
        {
            for (const auto& item : batch)
            {
                program.SetUniform("world", item.model);
                program.SetUniform("tint", glm::vec3(item.color));
                Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, indexCount,
                                                      Render::DataType::UInt);
            }
        }
    }

    inline void DrawPBRGrid(Render::OpenGL::ShaderProgram& program, Render::RenderQueue& queue,
                            uint32_t indexCount, Render::RenderQueueStats& stats)
    {
        const auto& grid = Sandbox::Scenes::PBRGrid();
        for (const auto batch : queue.Batches(stats))
        {
            program.SetUniform("metallic", grid[batch.front().dataIndex].metallic);
            for (const auto& item : batch)
            {
                program.SetUniform("model", item.model);
                program.SetUniform("roughness", grid[item.dataIndex].roughness);
                Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, indexCount,
                                                      Render::DataType::UInt);
            }
        }
    }

    inline void DrawHDRScene(Render::OpenGL::ShaderProgram& program,
                             std::span<const Sandbox::Scenes::Object> objects, uint32_t indexCount)
    {
        for (const auto& object : objects)
        {
            program.SetUniform("model", object.model);
            program.SetUniform("albedo", object.color);
            program.SetUniform("emissive", object.surface == Sandbox::Scenes::Surface::Emissive);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, indexCount,
                                                  Render::DataType::UInt);
        }
    }
} // namespace Eugenix::Tutorial

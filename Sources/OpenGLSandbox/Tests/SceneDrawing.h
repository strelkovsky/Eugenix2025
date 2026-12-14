#pragma once

#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "SandboxCommon/Scenes/Object.h"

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

    inline void DrawDeferredScene(Render::OpenGL::ShaderProgram& program,
                                  std::span<const Sandbox::Scenes::Object> objects, uint32_t indexCount)
    {
        for (const auto& object : objects)
        {
            program.SetUniform("world", object.model);
            program.SetUniform("tint", object.color);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, indexCount,
                                                  Render::DataType::UInt);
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

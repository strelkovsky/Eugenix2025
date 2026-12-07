#pragma once

#include <string_view>

#include <glad/glad.h>

#include "Render/OpenGL/ShaderProgram.h"

namespace Eugenix::Tutorial
{
    inline Render::OpenGL::ShaderStage CreateStage(std::string_view source, Render::ShaderStageType type)
    {
        Render::OpenGL::ShaderStage stage{ type };
        stage.Create();
        try
        {
            stage.CompileGLSL(source);
        }
        catch (...)
        {
            stage.Destroy();
            throw;
        }
        return stage;
    }

    inline Render::OpenGL::ShaderProgram MakeShaderProgram(std::string_view vertex, std::string_view fragment)
    {
        auto vs = CreateStage(vertex, Render::ShaderStageType::Vertex);
        Render::OpenGL::ShaderStage fs{ Render::ShaderStageType::Fragment };
        Render::OpenGL::ShaderProgram program;
        try
        {
            fs.Create();
            fs.CompileGLSL(fragment);
            program.Create();
            program.AttachStage(vs).AttachStage(fs).Build();
        }
        catch (...)
        {
            if (program.NativeHandle()) program.Destroy();
            if (fs.NativeHandle()) fs.Destroy();
            vs.Destroy();
            throw;
        }
        fs.Destroy();
        vs.Destroy();
        return program;
    }
}

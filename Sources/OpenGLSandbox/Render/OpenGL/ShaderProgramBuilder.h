#pragma once

#include <string_view>

#include "ShaderProgram.h"

namespace Eugenix::Render::OpenGL
{
    inline ShaderStage CreateStage(std::string_view source, ShaderStageType type)
    {
        ShaderStage stage{ type };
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

    inline ShaderProgram MakeShaderProgram(std::string_view vertex, std::string_view fragment)
    {
        auto vs = CreateStage(vertex, ShaderStageType::Vertex);
        ShaderStage fs{ ShaderStageType::Fragment };
        ShaderProgram program;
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

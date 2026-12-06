#pragma once

#include <string_view>

#include <glad/glad.h>

#include "Render/OpenGL/ShaderProgram.h"

namespace Eugenix::Tutorial
{
    inline Render::OpenGL::ShaderProgram MakeComputeProgram(std::string_view source)
    {
        using namespace Render;
        OpenGL::ShaderStage stage{ ShaderStageType::Compute };
        OpenGL::ShaderProgram program;

        stage.Create();
        try
        {
            stage.CompileGLSL(source);
            program.Create();
            program.AttachStage(stage).Build();
        }
        catch (...)
        {
            if (program.NativeHandle())
            {
                program.Destroy();
            }
            if (stage.NativeHandle())
            {
                stage.Destroy();
            }
            throw;
        }

        stage.Destroy();
        return program;
    }
}

#pragma once

#include <string_view>
#include <glad/glad.h>

#include "Render/OpenGL/ShaderProgram.h"

namespace Eugenix::Tutorial
{
    inline void BuildTessellationProgram(
        Render::OpenGL::ShaderProgram& program,
        std::string_view vertex,
        std::string_view control,
        std::string_view evaluation,
        std::string_view fragment)
    {
        using namespace Render;
        OpenGL::ShaderStage vs{ShaderStageType::Vertex};
        OpenGL::ShaderStage tcs{ShaderStageType::TessellationControl};
        OpenGL::ShaderStage tes{ShaderStageType::TessellationEvaluation};
        OpenGL::ShaderStage fs{ShaderStageType::Fragment};
        const auto cleanup = [&] {
            for (auto* stage : {&vs, &tcs, &tes, &fs})
                if (stage->NativeHandle()) stage->Destroy();
        };
        try
        {
            vs.Create();
            vs.CompileGLSL(vertex);
            tcs.Create();
            tcs.CompileGLSL(control);
            tes.Create();
            tes.CompileGLSL(evaluation);
            fs.Create();
            fs.CompileGLSL(fragment);
            program.Create();
            program.AttachStage(vs).AttachStage(tcs).AttachStage(tes).AttachStage(fs).Build();
            cleanup();
        }
        catch (...)
        {
            cleanup();
            if (program.NativeHandle()) program.Destroy();
            throw;
        }
    }
}

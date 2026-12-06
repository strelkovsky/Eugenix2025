#pragma once

#include <string_view>

#include <glad/glad.h>

#include "Render/OpenGL/ShaderProgram.h"

namespace Eugenix::Tutorial
{
    inline void BuildGeometryProgram(
        Render::OpenGL::ShaderProgram& program,
        std::string_view vertex,
        std::string_view geometry,
        std::string_view fragment)
    {
        using namespace Render;
        OpenGL::ShaderStage vs{ ShaderStageType::Vertex };
        OpenGL::ShaderStage gs{ ShaderStageType::Geometry };
        OpenGL::ShaderStage fs{ ShaderStageType::Fragment };
        const auto destroyStages = [&] {
            for (auto* stage : { &vs, &gs, &fs })
            {
                if (stage->NativeHandle())
                {
                    stage->Destroy();
                }
            }
        };

        try
        {
            vs.Create();
            vs.CompileGLSL(vertex);
            gs.Create();
            gs.CompileGLSL(geometry);
            fs.Create();
            fs.CompileGLSL(fragment);
            program.Create();
            program.AttachStage(vs).AttachStage(gs).AttachStage(fs).Build();
        }
        catch (...)
        {
            destroyStages();
            if (program.NativeHandle())
            {
                program.Destroy();
            }
            throw;
        }
        destroyStages();
    }
}

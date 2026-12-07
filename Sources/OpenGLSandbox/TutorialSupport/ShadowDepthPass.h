#pragma once

#include "ShaderProgram.h"
#include "ShadowMap.h"
#include "ShadowShaders.h"
#include "Render/OpenGL/Commands.h"

namespace Eugenix::Tutorial
{
    inline Render::OpenGL::ShaderProgram MakeShadowDepthProgram()
    {
        return MakeShaderProgram(ShadowShaders::depthVertex, ShadowShaders::depthFragment);
    }

    // The caller enables depth writes before clearing and chooses culling for each draw.
    inline void BeginShadowDepthPass(const ShadowMap& target, Render::OpenGL::ShaderProgram& program,
        const glm::mat4& lightViewProjection)
    {
        target.Bind();
        Render::OpenGL::Commands::Viewport(0, 0, target.Size(), target.Size());
        glClear(GL_DEPTH_BUFFER_BIT);
        program.Bind();
        program.SetUniform("lightViewProjection", lightViewProjection);
    }
}

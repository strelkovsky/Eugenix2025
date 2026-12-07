#pragma once

#include "FullscreenTriangle.h"
#include "ShaderProgram.h"
#include "ShadowShaders.h"
#include "Render/OpenGL/Sampler.h"

namespace Eugenix::Tutorial
{
    class ShadowMapPreview final
    {
    public:
        ShadowMapPreview() = default;
        ShadowMapPreview(const ShadowMapPreview&) = delete;
        ShadowMapPreview& operator=(const ShadowMapPreview&) = delete;

        void Create()
        {
            _program = MakeShaderProgram(fullscreenTriangleVertex, ShadowShaders::depthPreviewFragment);
            glCreateVertexArrays(1, &_vertexArray);
            _sampler.Create();
            // Read the stored depth while keeping comparison sampling available for lighting.
            glSamplerParameteri(_sampler.NativeHandle(), GL_TEXTURE_COMPARE_MODE, GL_NONE);
            _sampler.Parameter(Render::TextureParam::MinFilter, Render::TextureFilter::Nearest);
            _sampler.Parameter(Render::TextureParam::MagFilter, Render::TextureFilter::Nearest);
            _sampler.Parameter(Render::TextureParam::WrapS, Render::TextureWrapping::ClampToEdge);
            _sampler.Parameter(Render::TextureParam::WrapT, Render::TextureWrapping::ClampToEdge);
        }

        void Draw(GLuint depthTexture, glm::vec2 depthRange = { 0.0f, 1.0f })
        {
            _program.Bind();
            _program.SetUniform("depthRange", depthRange);
            glBindTextureUnit(0, depthTexture);
            _sampler.Bind(0);
            DrawFullscreenTriangle(_vertexArray);
            glBindSampler(0, 0);
            glBindTextureUnit(0, 0);
        }

        void Destroy()
        {
            _sampler.Destroy();
            glDeleteVertexArrays(1, &_vertexArray);
            _vertexArray = 0;
            _program.Destroy();
        }

    private:
        Render::OpenGL::ShaderProgram _program;
        GLuint _vertexArray{};
        Render::OpenGL::Sampler _sampler;
    };
}

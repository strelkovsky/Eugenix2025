#pragma once

#include <stdexcept>

#include <glad/glad.h>

namespace Eugenix::Tutorial
{
    class ShadowMap final
    {
    public:
        ShadowMap() = default;
        ShadowMap(const ShadowMap&) = delete;
        ShadowMap& operator=(const ShadowMap&) = delete;

        void Create(int size)
        {
            glCreateFramebuffers(1, &_fbo);
            glCreateTextures(GL_TEXTURE_2D, 1, &_depth);
            glTextureStorage2D(_depth, 1, GL_DEPTH_COMPONENT24, size, size);

            // Each PCF tap performs a single depth comparison.
            glTextureParameteri(_depth, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(_depth, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(_depth, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTextureParameteri(_depth, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
            glTextureParameteri(_depth, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
            glTextureParameteri(_depth, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
            constexpr float border[] = { 1, 1, 1, 1 };
            glTextureParameterfv(_depth, GL_TEXTURE_BORDER_COLOR, border);

            glNamedFramebufferTexture(_fbo, GL_DEPTH_ATTACHMENT, _depth, 0);
            glNamedFramebufferDrawBuffer(_fbo, GL_NONE);
            glNamedFramebufferReadBuffer(_fbo, GL_NONE);
            if (glCheckNamedFramebufferStatus(_fbo, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                Destroy();
                throw std::runtime_error("Failed to create shadow map framebuffer");
            }
            _size = size;
        }

        void Bind() const { glBindFramebuffer(GL_FRAMEBUFFER, _fbo); }
        int Size() const { return _size; }
        GLuint Texture() const { return _depth; }

        void Destroy()
        {
            glDeleteFramebuffers(1, &_fbo);
            glDeleteTextures(1, &_depth);
            _fbo = 0;
            _depth = 0;
            _size = 0;
        }

    private:
        GLuint _fbo{};
        GLuint _depth{};
        int _size{};
    };
}

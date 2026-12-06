#pragma once

#include <array>
#include <cstddef>
#include <stdexcept>
#include <utility>

#include <glad/glad.h>

namespace Eugenix::Render::OpenGL
{
    // The four channels used in OGLDev 35. Positions and normals remain in
    // world space; alpha in the position texture marks a geometry pixel.
    class GBuffer final
    {
    public:
        enum Channel : size_t { Position, Albedo, Normal, UV, Count };

        GBuffer() = default;
        GBuffer(const GBuffer&) = delete;
        GBuffer& operator=(const GBuffer&) = delete;

        void Resize(int width, int height)
        {
            if (width <= 0 || height <= 0) return;
            if (_fbo && width == _width && height == _height) return;

            // Create first, then replace: a failed resize leaves the previous
            // framebuffer intact and deletes all partially created resources.
            GBuffer next;
            try { next.create(width, height); }
            catch (...) { next.Destroy(); throw; }
            std::swap(_fbo, next._fbo);
            std::swap(_depth, next._depth);
            std::swap(_textures, next._textures);
            std::swap(_width, next._width);
            std::swap(_height, next._height);
            next.Destroy();
        }

        void BindForGeometry() const { glBindFramebuffer(GL_FRAMEBUFFER, _fbo); }
        GLuint Texture(Channel channel) const { return _textures[channel]; }

        void Destroy()
        {
            if (_depth) glDeleteRenderbuffers(1, &_depth);
            glDeleteTextures(static_cast<GLsizei>(_textures.size()), _textures.data());
            if (_fbo) glDeleteFramebuffers(1, &_fbo);
            _depth = _fbo = 0;
            _textures.fill(0);
            _width = _height = 0;
        }

    private:
        void create(int width, int height)
        {
            GLint colorAttachments = 0, drawBuffers = 0;
            glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &colorAttachments);
            glGetIntegerv(GL_MAX_DRAW_BUFFERS, &drawBuffers);
            if (colorAttachments < static_cast<GLint>(Count) || drawBuffers < static_cast<GLint>(Count))
                throw std::runtime_error("G-buffer requires four color attachments and draw buffers");

            _width = width;
            _height = height;
            glCreateFramebuffers(1, &_fbo);
            glCreateTextures(GL_TEXTURE_2D, static_cast<GLsizei>(Count), _textures.data());
            constexpr std::array<GLenum, Count> formats = {GL_RGBA16F, GL_RGBA8, GL_RGBA16F, GL_RG16F};
            constexpr std::array<GLenum, Count> attachments = {
                GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3};
            for (size_t i = 0; i < Count; ++i)
            {
                glTextureStorage2D(_textures[i], 1, formats[i], width, height);
                glTextureParameteri(_textures[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTextureParameteri(_textures[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTextureParameteri(_textures[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTextureParameteri(_textures[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glNamedFramebufferTexture(_fbo, attachments[i], _textures[i], 0);
            }
            glCreateRenderbuffers(1, &_depth);
            glNamedRenderbufferStorage(_depth, GL_DEPTH_COMPONENT24, width, height);
            glNamedFramebufferRenderbuffer(_fbo, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _depth);
            glNamedFramebufferDrawBuffers(_fbo, static_cast<GLsizei>(Count), attachments.data());
            if (glCheckNamedFramebufferStatus(_fbo, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
                throw std::runtime_error("Failed to create complete G-buffer framebuffer");
        }

        GLuint _fbo{};
        GLuint _depth{};
        std::array<GLuint, Count> _textures{};
        int _width{}, _height{};
    };
}

#pragma once

#include <stdexcept>
#include <utility>

#include <glad/glad.h>

namespace Eugenix::Tutorial
{
    // One RGBA16F color attachment, optionally with a depth renderbuffer.
    // Release live targets in onCleanup while the GL context is current.
    class HdrTarget final
    {
    public:
        enum class Depth { None, Depth24 };

        HdrTarget() = default;
        HdrTarget(const HdrTarget&) = delete;
        HdrTarget& operator=(const HdrTarget&) = delete;

        HdrTarget(HdrTarget&& other) noexcept { swap(other); }
        HdrTarget& operator=(HdrTarget&& other) noexcept
        {
            swap(other);
            return *this;
        }

        ~HdrTarget()
        {
            if (_framebuffer)
            {
                glDeleteFramebuffers(1, &_framebuffer);
            }
            if (_color)
            {
                glDeleteTextures(1, &_color);
            }
            if (_depth)
            {
                glDeleteRenderbuffers(1, &_depth);
            }
        }

        static HdrTarget Create(int width, int height, GLenum filter, Depth depth = Depth::None)
        {
            if (width <= 0 || height <= 0)
            {
                throw std::invalid_argument("HDR target dimensions must be positive");
            }

            HdrTarget target;
            target._width = width;
            target._height = height;
            glCreateFramebuffers(1, &target._framebuffer);
            glCreateTextures(GL_TEXTURE_2D, 1, &target._color);
            glTextureStorage2D(target._color, 1, GL_RGBA16F, width, height);
            glTextureParameteri(target._color, GL_TEXTURE_MIN_FILTER, filter);
            glTextureParameteri(target._color, GL_TEXTURE_MAG_FILTER, filter);
            glTextureParameteri(target._color, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(target._color, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(target._framebuffer, GL_COLOR_ATTACHMENT0, target._color, 0);
            glNamedFramebufferDrawBuffer(target._framebuffer, GL_COLOR_ATTACHMENT0);

            if (depth == Depth::Depth24)
            {
                glCreateRenderbuffers(1, &target._depth);
                glNamedRenderbufferStorage(target._depth, GL_DEPTH_COMPONENT24, width, height);
                glNamedFramebufferRenderbuffer(target._framebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, target._depth);
            }
            if (!target._framebuffer || !target._color || (depth == Depth::Depth24 && !target._depth) ||
                glCheckNamedFramebufferStatus(target._framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                throw std::runtime_error("Incomplete HDR framebuffer");
            }
            return target;
        }

        void Bind() const { glBindFramebuffer(GL_FRAMEBUFFER, _framebuffer); }
        GLuint Texture() const { return _color; }
        int Width() const { return _width; }
        int Height() const { return _height; }

    private:
        void swap(HdrTarget& other) noexcept
        {
            std::swap(_framebuffer, other._framebuffer);
            std::swap(_color, other._color);
            std::swap(_depth, other._depth);
            std::swap(_width, other._width);
            std::swap(_height, other._height);
        }

        GLuint _framebuffer{};
        GLuint _color{};
        GLuint _depth{};
        int _width{};
        int _height{};
    };
}

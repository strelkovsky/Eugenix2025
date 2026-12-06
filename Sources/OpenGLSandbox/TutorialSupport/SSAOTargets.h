#pragma once

#include <iterator>
#include <stdexcept>
#include <utility>

#include <glad/glad.h>

namespace Eugenix::Tutorial
{
    class SSAOTargets final
    {
    public:
        enum class PositionSource { ViewPositionTexture, ReconstructFromDepth };

        explicit SSAOTargets(PositionSource source) : _source(source) {}
        SSAOTargets(const SSAOTargets&) = delete;
        SSAOTargets& operator=(const SSAOTargets&) = delete;

        ~SSAOTargets() { Destroy(); }

        void Resize(int width, int height)
        {
            if (width <= 0 || height <= 0 || (width == _buffers.width && height == _buffers.height))
            {
                return;
            }

            SSAOTargets next(_source);
            next._buffers.width = width;
            next._buffers.height = height;
            next.createGeometry();
            next.createOcclusion(next._buffers.rawFramebuffer, next._buffers.raw);
            next.createOcclusion(next._buffers.blurFramebuffer, next._buffers.blurred);
            std::swap(_buffers, next._buffers);
        }

        void Geometry() const { glBindFramebuffer(GL_FRAMEBUFFER, _buffers.geometry); }
        void AO() const { glBindFramebuffer(GL_FRAMEBUFFER, _buffers.rawFramebuffer); }
        void Blur() const { glBindFramebuffer(GL_FRAMEBUFFER, _buffers.blurFramebuffer); }

        GLuint Position() const { return _buffers.position; }
        GLuint Depth() const { return _buffers.depthTexture; }
        GLuint Normal() const { return _buffers.normal; }
        GLuint Color() const { return _buffers.albedo; }
        GLuint Raw() const { return _buffers.raw; }
        GLuint Blurred() const { return _buffers.blurred; }

        void Destroy()
        {
            if (!_buffers.width)
            {
                return;
            }

            const GLuint framebuffers[] = { _buffers.geometry, _buffers.rawFramebuffer, _buffers.blurFramebuffer };
            const GLuint textures[] = {
                _buffers.position, _buffers.depthTexture, _buffers.normal, _buffers.albedo, _buffers.raw, _buffers.blurred
            };
            glDeleteFramebuffers(static_cast<GLsizei>(std::size(framebuffers)), framebuffers);
            glDeleteTextures(static_cast<GLsizei>(std::size(textures)), textures);
            glDeleteRenderbuffers(1, &_buffers.depthRenderbuffer);
            _buffers = {};
        }

    private:
        GLuint createTexture(GLenum format) const
        {
            GLuint texture{};
            glCreateTextures(GL_TEXTURE_2D, 1, &texture);
            if (!texture)
            {
                throw std::runtime_error("Failed to create SSAO texture");
            }
            glTextureStorage2D(texture, 1, format, _buffers.width, _buffers.height);
            glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            return texture;
        }

        static GLuint createFramebuffer()
        {
            GLuint framebuffer{};
            glCreateFramebuffers(1, &framebuffer);
            if (!framebuffer)
            {
                throw std::runtime_error("Failed to create SSAO framebuffer");
            }
            return framebuffer;
        }

        void createGeometry()
        {
            _buffers.geometry = createFramebuffer();
            _buffers.normal = createTexture(GL_RGBA16F);
            _buffers.albedo = createTexture(GL_RGBA8);
            constexpr GLenum colors[] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };
            int index = 0;
            if (_source == PositionSource::ViewPositionTexture)
            {
                _buffers.position = createTexture(GL_RGBA16F);
                glNamedFramebufferTexture(_buffers.geometry, colors[index++], _buffers.position, 0);

                glCreateRenderbuffers(1, &_buffers.depthRenderbuffer);
                if (!_buffers.depthRenderbuffer)
                {
                    throw std::runtime_error("Failed to create SSAO depth renderbuffer");
                }
                glNamedRenderbufferStorage(_buffers.depthRenderbuffer, GL_DEPTH_COMPONENT24, _buffers.width, _buffers.height);
                glNamedFramebufferRenderbuffer(_buffers.geometry, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _buffers.depthRenderbuffer);
            }
            else
            {
                _buffers.depthTexture = createTexture(GL_DEPTH_COMPONENT24);
                glNamedFramebufferTexture(_buffers.geometry, GL_DEPTH_ATTACHMENT, _buffers.depthTexture, 0);
            }
            glNamedFramebufferTexture(_buffers.geometry, colors[index++], _buffers.normal, 0);
            glNamedFramebufferTexture(_buffers.geometry, colors[index++], _buffers.albedo, 0);
            glNamedFramebufferDrawBuffers(_buffers.geometry, index, colors);
            if (glCheckNamedFramebufferStatus(_buffers.geometry, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                throw std::runtime_error("Incomplete SSAO geometry framebuffer");
            }
        }

        void createOcclusion(GLuint& framebuffer, GLuint& texture) const
        {
            framebuffer = createFramebuffer();
            texture = createTexture(GL_R16F);
            glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, texture, 0);
            glNamedFramebufferDrawBuffer(framebuffer, GL_COLOR_ATTACHMENT0);
            if (glCheckNamedFramebufferStatus(framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                throw std::runtime_error("Incomplete SSAO occlusion framebuffer");
            }
        }

        struct Buffers
        {
            int width{}, height{};
            GLuint geometry{}, rawFramebuffer{}, blurFramebuffer{};
            GLuint position{}, depthRenderbuffer{}, depthTexture{};
            GLuint normal{}, albedo{}, raw{}, blurred{};
        };

        PositionSource _source;
        Buffers _buffers;
    };
}

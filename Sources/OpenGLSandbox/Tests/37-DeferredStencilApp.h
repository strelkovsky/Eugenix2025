#pragma once
#include "GeometryUpload.h"
#include "SandboxCommon/Scenes/Deferred.h"
#include "SceneDrawing.h"
#include "SandboxCommon/UI/OGLDev/Lighting.h"
#include "SandboxCommon/Imaging/Patterns.h"
#include "TextureUpload.h"

#include "36-DeferredLightingApp.h"

namespace Eugenix::Deferred37
{
    inline constexpr std::string_view stencilFragment = R"glsl(
#version 460 core
void main() { }
)glsl";
    inline constexpr std::string_view presentFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D lighting;
out vec4 color;
void main() { color = vec4(texture(lighting, uv).rgb, 1.0); }
)glsl";

    // Separate FBOs avoid sampling textures that are attached to the active draw FBO.
    // Both FBOs share the same depth/stencil renderbuffer.
    class Buffers final
    {
    public:
        enum Channel : size_t { Position, Albedo, Normal, UV, Count };
        Buffers() = default;
        Buffers(const Buffers&) = delete;
        Buffers& operator=(const Buffers&) = delete;
        void Resize(int width, int height)
        {
            if (width <= 0 || height <= 0 || (_geometry && _width == width && _height == height)) return;
            Buffers next;
            try { next.create(width, height); } catch (...) { next.Destroy(); throw; }
            std::swap(_geometry, next._geometry); std::swap(_lightingFbo, next._lightingFbo);
            std::swap(_depthStencil, next._depthStencil); std::swap(_lighting, next._lighting);
            std::swap(_textures, next._textures); std::swap(_width, next._width); std::swap(_height, next._height);
            next.Destroy();
        }
        void BindForGeometry() const { glBindFramebuffer(GL_FRAMEBUFFER, _geometry); }
        void BindForLighting() const { glBindFramebuffer(GL_FRAMEBUFFER, _lightingFbo); }
        GLuint Texture(Channel channel) const { return _textures[channel]; }
        GLuint LightingTexture() const { return _lighting; }
        void Destroy()
        {
            if (_geometry) glDeleteFramebuffers(1, &_geometry);
            if (_lightingFbo) glDeleteFramebuffers(1, &_lightingFbo);
            if (_depthStencil) glDeleteRenderbuffers(1, &_depthStencil);
            if (_lighting) glDeleteTextures(1, &_lighting);
            glDeleteTextures(static_cast<GLsizei>(_textures.size()), _textures.data());
            _geometry = _lightingFbo = _depthStencil = _lighting = 0;
            _textures.fill(0); _width = _height = 0;
        }
    private:
        void create(int width, int height)
        {
            GLint attachments = 0, draws = 0;
            glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &attachments); glGetIntegerv(GL_MAX_DRAW_BUFFERS, &draws);
            if (attachments < Count || draws < Count) throw std::runtime_error("Deferred 37 requires four color attachments");
            _width = width; _height = height;
            glCreateFramebuffers(1, &_geometry); glCreateFramebuffers(1, &_lightingFbo);
            glCreateTextures(GL_TEXTURE_2D, static_cast<GLsizei>(Count), _textures.data());
            constexpr std::array<GLenum, Count> formats = {GL_RGBA16F, GL_RGBA8, GL_RGBA16F, GL_RG16F};
            constexpr std::array<GLenum, Count> targets = {GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3};
            for (size_t i = 0; i < Count; ++i) {
                glTextureStorage2D(_textures[i], 1, formats[i], width, height);
                glTextureParameteri(_textures[i], GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTextureParameteri(_textures[i], GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTextureParameteri(_textures[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTextureParameteri(_textures[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glNamedFramebufferTexture(_geometry, targets[i], _textures[i], 0);
            }
            glNamedFramebufferDrawBuffers(_geometry, static_cast<GLsizei>(Count), targets.data());
            glCreateTextures(GL_TEXTURE_2D, 1, &_lighting);
            glTextureStorage2D(_lighting, 1, GL_RGBA16F, width, height);
            glTextureParameteri(_lighting, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(_lighting, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(_lighting, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_lighting, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(_lightingFbo, GL_COLOR_ATTACHMENT0, _lighting, 0);
            glNamedFramebufferDrawBuffer(_lightingFbo, GL_COLOR_ATTACHMENT0);
            glCreateRenderbuffers(1, &_depthStencil);
            glNamedRenderbufferStorage(_depthStencil, GL_DEPTH24_STENCIL8, width, height);
            glNamedFramebufferRenderbuffer(_geometry, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _depthStencil);
            glNamedFramebufferRenderbuffer(_lightingFbo, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _depthStencil);
            if (glCheckNamedFramebufferStatus(_geometry, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
                glCheckNamedFramebufferStatus(_lightingFbo, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
                throw std::runtime_error("Failed to create deferred 37 framebuffers");
        }
        GLuint _geometry{}, _lightingFbo{}, _depthStencil{}, _lighting{};
        std::array<GLuint, Count> _textures{};
        int _width{}, _height{};
    };
}

namespace Eugenix
{
    class OGLDevDeferred37App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _geometryProgram = MakeShaderProgram(Deferred35::geometryVertex, Deferred35::geometryFragment);
            _directionalProgram = MakeShaderProgram(Deferred35::displayVertex, Deferred36::directionalFragment);
            _pointProgram = MakeShaderProgram(Deferred36::lightVertex, Deferred36::pointFragment);
            _stencilProgram = MakeShaderProgram(Deferred36::lightVertex, Deferred37::stencilFragment);
            _presentProgram = MakeShaderProgram(Deferred35::displayVertex, Deferred37::presentFragment);
            if (!Tutorial::UploadGeometry(Sandbox::Scenes::DeferredCube().data, Geometry::VertexFormat::Textured,
                                          _meshVao, _vertexBuffer, _indexBuffer, _indexCount))
                return false;
            Tutorial::UploadTexture(_checkerTexture, Sandbox::Patterns::DeferredChecker());
            if (!Tutorial::UploadGeometry(Geometry::CreateSphere(32, 24, 1.f), Geometry::VertexFormat::Position,
                                          _sphereVao, _sphereVertices, _sphereIndices, _sphereIndexCount))
                return false;
            _screenVao.Create(); _gBuffer.Resize(width(), height());
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }
        void onUpdate(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animate) _time += dt;
        }
        void onResize() override { _resizePending = true; }
        void onRender() override
        {
            using namespace Render;
            if (_resizePending) { _gBuffer.Resize(width(), height()); _resizePending = false; }
            const auto viewProjection = glm::perspective(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) * _camera.CalculateViewMatrix();
            _gBuffer.BindForGeometry();
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glDisable(GL_STENCIL_TEST); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
            glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _geometryProgram.Bind(&_stateCache); _geometryProgram.SetUniform("viewProjection", viewProjection);
            _geometryProgram.SetUniform("albedoTexture", 0); _checkerTexture.Bind(0); _meshVao.Bind(&_stateCache);
            const float angle = _time * 0.35f;
            Sandbox::Scenes::QueueDeferredScene(_geometryQueue, _camera.getCameraPosition(), angle, -angle,
                                                {viewProjection, Math::Frustum::NearNO,
                                                 _queueStats.frustumCulling, &_queueDebug});
            Tutorial::DrawQueue(_geometryProgram, _geometryQueue, _indexCount, _queueStats,
                                _sceneInstances, Sandbox::Scenes::InstanceLayout::Deferred);

            // The lighting framebuffer shares geometry depth/stencil but has its own color texture.
            _gBuffer.BindForLighting(); glDepthMask(GL_FALSE); glDisable(GL_DEPTH_TEST);
            glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT);
            for (int i = 0; i < 3; ++i) glBindTextureUnit(i, _gBuffer.Texture(static_cast<Deferred37::Buffers::Channel>(i)));
            glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE);
            if (_settings.directional) {
                _directionalProgram.Bind(&_stateCache); setCommon(_directionalProgram);
                _screenVao.Bind(&_stateCache); OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            }
            if (_settings.points) {
                _sphereVao.Bind(&_stateCache); glFrontFace(GL_CCW);

                // Depth clamp keeps the closed volumes valid at the near and far planes,
                // including when the camera is inside a light volume.
                glEnable(GL_DEPTH_CLAMP); glEnable(GL_STENCIL_TEST);

                for (const auto& light : Sandbox::Scenes::DeferredLights(_time))
                {
                    const auto transform = viewProjection * light.volume;

                    // Z-fail stencil: back faces behind scene increment, front faces decrement.
                    glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST);
                    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE); glStencilMask(0xff);
                    glClearStencil(0); glClear(GL_STENCIL_BUFFER_BIT);
                    glStencilFunc(GL_ALWAYS, 0, 0xff);
                    glStencilOpSeparate(GL_BACK, GL_KEEP, GL_INCR_WRAP, GL_KEEP);
                    glStencilOpSeparate(GL_FRONT, GL_KEEP, GL_DECR_WRAP, GL_KEEP);
                    _stencilProgram.Bind(&_stateCache); _stencilProgram.SetUniform("transform", transform);
                    OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _sphereIndexCount, DataType::UInt);

                    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glStencilMask(0);
                    glStencilFunc(GL_NOTEQUAL, 0, 0xff); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
                    glDisable(GL_DEPTH_TEST); glEnable(GL_CULL_FACE); glCullFace(GL_FRONT);
                    glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE);
                    _pointProgram.Bind(&_stateCache); setCommon(_pointProgram);
                    _pointProgram.SetUniform("transform", transform);
                    _pointProgram.SetUniform("lightPosition", light.position);
                    _pointProgram.SetUniform("lightColor", light.color);
                    _pointProgram.SetUniform("intensity", light.intensity);
                    OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _sphereIndexCount, DataType::UInt);
                }
                glDisable(GL_DEPTH_CLAMP); glDisable(GL_STENCIL_TEST);
            }
            // Resolve linear HDR accumulation into the window; framebuffer sRGB handles output encoding.
            glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glStencilMask(0xff);
            glBindFramebuffer(GL_FRAMEBUFFER, 0); glDisable(GL_DEPTH_TEST);
            _presentProgram.Bind(&_stateCache); _presentProgram.SetUniform("lighting", 0);
            glBindTextureUnit(0, _gBuffer.LightingTexture()); _screenVao.Bind(&_stateCache);
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
        }
        void onDebugUI() override
        {
            Sandbox::UI::DrawDeferredStencil(_settings, _camera);
        }
        void onCleanup() override
        {
            _sceneInstances.Destroy();
            _gBuffer.Destroy(); _meshVao.Destroy(); _screenVao.Destroy(); _sphereVao.Destroy();
            _vertexBuffer.Destroy(); _indexBuffer.Destroy(); _sphereVertices.Destroy(); _sphereIndices.Destroy();
            _checkerTexture.Destroy(); _geometryProgram.Destroy(); _directionalProgram.Destroy(); _pointProgram.Destroy();
            _stencilProgram.Destroy(); _presentProgram.Destroy();
        }
    private:
        void setCommon(Render::OpenGL::ShaderProgram& program)
        {
            program.SetUniform("positions", 0); program.SetUniform("albedo", 1); program.SetUniform("normals", 2);
            program.SetUniform("screenSize", glm::vec2(float(width()), float(height())));
            program.SetUniform("eyePosition", _camera.getCameraPosition());
        }

        Camera _camera{glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f};
        Deferred37::Buffers _gBuffer;
        Render::OpenGL::Buffer _vertexBuffer, _indexBuffer, _sphereVertices, _sphereIndices;
        Render::OpenGL::VertexArray _meshVao, _screenVao, _sphereVao;
        Render::OpenGL::Texture2D _checkerTexture;
        Render::OpenGL::ShaderProgram _geometryProgram, _directionalProgram, _pointProgram, _stencilProgram, _presentProgram;
        Render::RenderQueue _geometryQueue;
        Render::OpenGL::Buffer _sceneInstances;
        uint32_t _indexCount{}, _sphereIndexCount{};
        float _time{0.35f};
        Sandbox::UI::DeferredLightingSettings _settings;
        bool _resizePending{};
    };
}


#pragma once
#include "GeometryUpload.h"
#include "SandboxCommon/Scenes/Deferred.h"
#include "SceneDrawing.h"
#include "SandboxCommon/UI/OGLDev/Lighting.h"
#include "SandboxCommon/Imaging/Patterns.h"
#include "TextureUpload.h"

#include "35-DeferredShadingApp.h"

namespace Eugenix::Deferred36
{
    inline constexpr std::string_view lightVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
uniform mat4 transform;
void main() { gl_Position = transform * vec4(position, 1.0); }
)glsl";
    inline constexpr std::string_view directionalFragment = R"glsl(
#version 460 core
uniform sampler2D positions;
uniform sampler2D albedo;
uniform sampler2D normals;
uniform vec2 screenSize;
uniform vec3 eyePosition;
out vec4 color;
void main() {
    vec2 uv = gl_FragCoord.xy / screenSize;
    vec4 p = texture(positions, uv);
    if (p.a < 0.5) discard;
    vec3 n = normalize(texture(normals, uv).xyz);
    vec3 l = normalize(vec3(0.35, 1.0, 0.45));
    vec3 v = normalize(eyePosition - p.xyz);
    float diffuse = max(dot(n, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(reflect(-l, n), v), 0.0), 32.0) * 0.2 : 0.0;
    color = vec4(texture(albedo, uv).rgb * (0.10 + 0.30 * diffuse) + vec3(specular), 0.0);
}
)glsl";
    inline constexpr std::string_view pointFragment = R"glsl(
#version 460 core
uniform sampler2D positions;
uniform sampler2D albedo;
uniform sampler2D normals;
uniform vec2 screenSize;
uniform vec3 eyePosition;
uniform vec3 lightPosition;
uniform vec3 lightColor;
uniform float intensity;
out vec4 color;
void main() {
    vec2 uv = gl_FragCoord.xy / screenSize;
    vec4 p = texture(positions, uv);
    if (p.a < 0.5) discard;
    vec3 offset = lightPosition - p.xyz;
    float distanceToLight = length(offset);
    vec3 l = offset / max(distanceToLight, 0.0001);
    vec3 n = normalize(texture(normals, uv).xyz);
    vec3 v = normalize(eyePosition - p.xyz);
    float diffuse = max(dot(n, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(reflect(-l, n), v), 0.0), 32.0) * 0.3 : 0.0;
    float attenuation = 1.0 + 0.35 * distanceToLight + 0.44 * distanceToLight * distanceToLight;
    color = vec4((texture(albedo, uv).rgb * diffuse + vec3(specular)) * lightColor * intensity / attenuation, 0.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevDeferred36App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _geometryProgram = MakeShaderProgram(Deferred35::geometryVertex, Deferred35::geometryFragment);
            _directionalProgram = MakeShaderProgram(Deferred35::displayVertex, Deferred36::directionalFragment);
            _pointProgram = MakeShaderProgram(Deferred36::lightVertex, Deferred36::pointFragment);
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
            glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
            glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _geometryProgram.Bind(&_stateCache); _geometryProgram.SetUniform("viewProjection", viewProjection);
            _geometryProgram.SetUniform("albedoTexture", 0); _checkerTexture.Bind(0); _meshVao.Bind(&_stateCache);
            const float angle = _time * 0.35f;
            Sandbox::Scenes::QueueDeferredScene(_geometryQueue, _camera.getCameraPosition(), angle, -angle,
                                                {viewProjection, Math::Frustum::NearNO,
                                                 _queueStats.frustumCulling, &_queueDebug});
            Tutorial::DrawQueue(_geometryProgram, _geometryQueue, _indexCount, _queueStats,
                                _sceneInstances, Sandbox::Scenes::InstanceLayout::Deferred);

            glBindFramebuffer(GL_FRAMEBUFFER, 0); glDepthMask(GL_FALSE); glDisable(GL_DEPTH_TEST);
            glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
            for (int i = 0; i < 3; ++i) glBindTextureUnit(i, _gBuffer.Texture(static_cast<OpenGL::GBuffer::Channel>(i)));
            glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE);
            if (_settings.directional) {
                _directionalProgram.Bind(&_stateCache); setCommon(_directionalProgram);
                _screenVao.Bind(&_stateCache); OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            }
            if (_settings.points) {
                _pointProgram.Bind(&_stateCache); setCommon(_pointProgram); _sphereVao.Bind(&_stateCache);
                glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW);

                for (const auto& light : Sandbox::Scenes::DeferredLights(_time))
                {
                    _pointProgram.SetUniform("transform", viewProjection * light.volume);
                    _pointProgram.SetUniform("lightPosition", light.position);
                    _pointProgram.SetUniform("lightColor", light.color);
                    _pointProgram.SetUniform("intensity", light.intensity);
                    OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _sphereIndexCount, DataType::UInt);
                }
            }
            glDisable(GL_CULL_FACE); glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
        }
        void onDebugUI() override
        {
            Sandbox::UI::DrawDeferredLighting(_settings);
        }
        void onCleanup() override
        {
            _sceneInstances.Destroy();
            _gBuffer.Destroy(); _meshVao.Destroy(); _screenVao.Destroy(); _sphereVao.Destroy();
            _vertexBuffer.Destroy(); _indexBuffer.Destroy(); _sphereVertices.Destroy(); _sphereIndices.Destroy();
            _checkerTexture.Destroy(); _geometryProgram.Destroy(); _directionalProgram.Destroy(); _pointProgram.Destroy();
        }
    private:
        void setCommon(Render::OpenGL::ShaderProgram& program)
        {
            program.SetUniform("positions", 0); program.SetUniform("albedo", 1); program.SetUniform("normals", 2);
            program.SetUniform("screenSize", glm::vec2(float(width()), float(height())));
            program.SetUniform("eyePosition", _camera.getCameraPosition());
        }

        Camera _camera{glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f};
        Render::OpenGL::GBuffer _gBuffer;
        Render::OpenGL::Buffer _vertexBuffer, _indexBuffer, _sphereVertices, _sphereIndices;
        Render::OpenGL::VertexArray _meshVao, _screenVao, _sphereVao;
        Render::OpenGL::Texture2D _checkerTexture;
        Render::OpenGL::ShaderProgram _geometryProgram, _directionalProgram, _pointProgram;
        Render::RenderQueue _geometryQueue;
        Render::OpenGL::Buffer _sceneInstances;
        uint32_t _indexCount{}, _sphereIndexCount{};
        float _time{0.35f};
        Sandbox::UI::DeferredLightingSettings _settings;
        bool _resizePending{};
    };
}


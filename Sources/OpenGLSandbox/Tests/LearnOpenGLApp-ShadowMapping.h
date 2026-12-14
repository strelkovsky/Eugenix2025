#pragma once
#include "GeometryUpload.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SceneDrawing.h"
#include "SandboxCommon/UI/LearnOpenGL/Lighting.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "42-ShadowPCFApp.h"
#include "TestUtils.h"

namespace Eugenix::LearnShadowMapping
{
    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec3 worldPos;
in vec3 worldNormal;
in vec4 lightClip;
uniform sampler2DShadow shadowMap;
uniform vec3 lightDirection;
uniform vec3 tint;
uniform float depthBias;
uniform float pcfRadius;
uniform float screenWidth;
uniform int slopeBias;
uniform int usePCF;
uniform int viewMode;
out vec4 color;

void main()
{
    vec3 n = normalize(worldNormal);
    float ndl = max(dot(n, lightDirection), 0.0);
    vec3 coords = lightClip.xyz / lightClip.w * 0.5 + 0.5;
    bool inside = all(greaterThanEqual(coords, vec3(0.0))) && all(lessThanEqual(coords, vec3(1.0)));
    float hardVisibility = 1.0;
    float softVisibility = 1.0;
    if (inside)
    {
        float bias = depthBias * (slopeBias != 0 ? 1.0 + 2.0 * (1.0 - ndl) : 1.0);
        float reference = coords.z - bias;
        hardVisibility = texture(shadowMap, vec3(coords.xy, reference));
        vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
        softVisibility = 0.0;
        for (int y = -1; y <= 1; ++y)
        {
            for (int x = -1; x <= 1; ++x)
            {
                vec2 offset = vec2(x, y) * texel * pcfRadius;
                softVisibility += texture(shadowMap, vec3(coords.xy + offset, reference));
            }
        }
        softVisibility /= 9.0;
    }
    bool useSoft = usePCF != 0;
    if (viewMode == 3)
    {
        useSoft = gl_FragCoord.x >= screenWidth * 0.5;
    }
    float visibility = useSoft ? softVisibility : hardVisibility;
    vec3 result = tint * (0.18 + 0.82 * ndl * visibility);
    if (viewMode == 1) result = vec3(visibility);
    if (viewMode == 2 && !inside) result = mix(result, vec3(1.0, 0.05, 0.7), 0.7);
    if (viewMode == 3 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(result, 1.0);
}
)glsl";

    inline constexpr std::string_view previewVertex = R"glsl(
#version 460 core
out vec2 uv;

void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view previewFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D depthMap;
uniform float previewMin;
uniform float previewMax;
out vec4 color;

void main()
{
    float depth = texture(depthMap, uv).r;
    depth = clamp((depth - previewMin) / max(previewMax - previewMin, 0.001), 0.0, 1.0);
    color = vec4(vec3(depth), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLShadowMappingApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _depthProgram = MakeShaderProgram(PCF42::depthVertex, PCF42::depthFragment);
            _sceneProgram = MakeShaderProgram(PCF42::sceneVertex, LearnShadowMapping::sceneFragment);
            _previewProgram = MakeShaderProgram(LearnShadowMapping::previewVertex, LearnShadowMapping::previewFragment);
            if (!Tutorial::UploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                          _meshArray, _vertices, _indices, _indexCount))
                return false;
            _screenArray.Create();
            _shadowMap.Create(shadowSize);
            glCreateSamplers(1, &_rawDepthSampler);
            glSamplerParameteri(_rawDepthSampler, GL_TEXTURE_COMPARE_MODE, GL_NONE);
            glSamplerParameteri(_rawDepthSampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glSamplerParameteri(_rawDepthSampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glSamplerParameteri(_rawDepthSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glSamplerParameteri(_rawDepthSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animate)
            {
                _angle += deltaTime * 0.5f;
            }
        }

        void onRender() override
        {
            const auto objects = Sandbox::Scenes::ShadowMapping(_angle);

            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            const float azimuth = glm::radians(_settings.lightAzimuth);
            const float elevation = glm::radians(_settings.lightElevation);
            const glm::vec3 toLight = glm::normalize(glm::vec3(
                std::cos(elevation) * std::cos(azimuth),
                std::sin(elevation),
                std::cos(elevation) * std::sin(azimuth)
            ));
            const auto lightViewProjection =
                glm::ortho(-_settings.extent, _settings.extent, -_settings.extent, _settings.extent, 0.1f,
                           35.0f) *
                glm::lookAt(toLight * 15.0f, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();

            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glDisable(GL_CULL_FACE);
            _shadowMap.Bind();
            OpenGL::Commands::Viewport(0, 0, shadowSize, shadowSize);
            glClear(GL_DEPTH_BUFFER_BIT);
            _depthProgram.Bind();
            _depthProgram.SetUniform("lightViewProjection", lightViewProjection);
            _meshArray.Bind();
            Tutorial::DrawTintedScene(_depthProgram, objects.floor, _indexCount);
            if (_settings.frontFaceCulling)
            {
                glEnable(GL_CULL_FACE);
                glCullFace(GL_FRONT);
            }
            Tutorial::DrawTintedScene(_depthProgram, objects.cubes, _indexCount);
            if (_settings.frontFaceCulling)
            {
                glCullFace(GL_BACK);
                glDisable(GL_CULL_FACE);
            }

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glClearColor(0.035f, 0.050f, 0.075f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            if (_settings.viewMode == 4)
            {
                glDisable(GL_DEPTH_TEST);
                glBindTextureUnit(1, _shadowMap.Texture());
                glBindSampler(1, _rawDepthSampler);
                _previewProgram.Bind();
                _previewProgram.SetUniform("depthMap", 1);
                _previewProgram.SetUniform("previewMin", _settings.previewMin);
                _previewProgram.SetUniform("previewMax", _settings.previewMax);
                _screenArray.Bind();
                OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
                glBindSampler(1, 0);
                glBindTextureUnit(1, 0);
                glEnable(GL_DEPTH_TEST);
                return;
            }

            glBindSampler(0, 0);
            glBindTextureUnit(0, _shadowMap.Texture());
            _sceneProgram.Bind();
            _sceneProgram.SetUniform("viewProjection", viewProjection);
            _sceneProgram.SetUniform("lightViewProjection", lightViewProjection);
            _sceneProgram.SetUniform("lightDirection", toLight);
            _sceneProgram.SetUniform("shadowMap", 0);
            _sceneProgram.SetUniform("depthBias", _settings.bias);
            _sceneProgram.SetUniform("slopeBias", _settings.slopeBias);
            _sceneProgram.SetUniform("pcfRadius", _settings.pcfRadius);
            _sceneProgram.SetUniform("screenWidth", float(width()));
            _sceneProgram.SetUniform("usePCF", _settings.pcf);
            _sceneProgram.SetUniform("viewMode", _settings.viewMode);
            _meshArray.Bind();
            Tutorial::DrawTintedScene(_sceneProgram, objects.floor, _indexCount);
            Tutorial::DrawTintedScene(_sceneProgram, objects.cubes, _indexCount);
        }

        void onDebugUI() override
        {
            Sandbox::UI::DrawShadowMapping(_settings, shadowSize);
        }

        void onCleanup() override
        {
            glBindSampler(1, 0);
            glBindTextureUnit(1, 0);
            if (_rawDepthSampler)
            {
                glDeleteSamplers(1, &_rawDepthSampler);
                _rawDepthSampler = 0;
            }
            _shadowMap.Destroy();
            _meshArray.Destroy();
            _screenArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _depthProgram.Destroy();
            _sceneProgram.Destroy();
            _previewProgram.Destroy();
        }

    private:
        static constexpr int shadowSize = 512;
        Camera _camera
        {
            glm::vec3(6.0f, 5.0f, 9.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -123.0f,
            -24.0f,
            4.0f,
            0.12f
        };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::VertexArray _screenArray;
        Render::OpenGL::ShaderProgram _depthProgram;
        Render::OpenGL::ShaderProgram _sceneProgram;
        Render::OpenGL::ShaderProgram _previewProgram;
        PCF42::ShadowMap _shadowMap;
        GLuint _rawDepthSampler{};
        uint32_t _indexCount{};
        Sandbox::UI::ShadowMappingSettings _settings;
        float _angle{};
    };
}

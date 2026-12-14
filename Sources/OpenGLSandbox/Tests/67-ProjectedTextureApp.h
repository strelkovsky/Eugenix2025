#pragma once
#include "GeometryUpload.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SceneDrawing.h"
#include "SandboxCommon/UI/OGLDev/Shadows.h"
#include "SandboxCommon/Imaging/Patterns.h"
#include "TextureUpload.h"

#include <cmath>
#include <cstdint>
#include <string_view>

#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"
#include "42-ShadowPCFApp.h"
#include "TestUtils.h"

namespace Eugenix::ProjectedTextureTutorial67
{
    inline constexpr std::string_view sceneVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
uniform mat4 model;
uniform mat4 viewProjection;
uniform mat4 projectorViewProjection;
out vec3 worldPosition;
out vec3 worldNormal;
out vec4 projectorClip;

void main()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    projectorClip = projectorViewProjection * world;
    gl_Position = viewProjection * world;
}
)glsl";

    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
in vec4 projectorClip;
uniform sampler2D projectedTexture;
uniform sampler2DShadow projectorDepth;
uniform vec3 projectorPosition;
uniform vec3 tint;
uniform float intensity;
uniform float depthBias;
uniform int projectionEnabled;
uniform int useOcclusion;
uniform int displayMode;
uniform int splitView;
uniform float screenWidth;
out vec4 color;

void main()
{
    vec3 n = normalize(worldNormal);
    vec3 toProjector = normalize(projectorPosition - worldPosition);
    float incidence = max(dot(n, toProjector), 0.0);
    vec3 base = tint * (0.18 + 0.30 * max(dot(n, normalize(vec3(0.5, 1.0, 0.7))), 0.0));
    vec3 projection = vec3(0.0);
    vec2 uv = vec2(0.0);
    float inside = 0.0;
    float visible = 0.0;
    // Derivatives must be evaluated before the non-uniform frustum branch.
    vec2 derivativeUV = projectorClip.xy / max(abs(projectorClip.w), 0.00001) * 0.5 + 0.5;
    vec2 uvDx = dFdx(derivativeUV);
    vec2 uvDy = dFdy(derivativeUV);

    // Clip against all six planes before using texture coordinates. w <= 0
    // represents points behind a perspective projector.
    if (projectorClip.w > 0.0)
    {
        vec3 ndc = projectorClip.xyz / projectorClip.w;
        if (all(lessThanEqual(abs(ndc), vec3(1.0))))
        {
            vec3 coords = ndc * 0.5 + 0.5;
            uv = coords.xy;
            inside = 1.0;
            visible = 1.0;
            if (useOcclusion != 0)
            {
                float bias = depthBias * (1.0 + 2.0 * (1.0 - incidence));
                visible = texture(projectorDepth, vec3(uv, coords.z - bias));
            }
            projection = textureGrad(projectedTexture, uv, uvDx, uvDy).rgb * intensity * incidence * visible;
        }
    }

    bool enabled = projectionEnabled != 0 && (splitView == 0 || gl_FragCoord.x >= screenWidth * 0.5);
    vec3 result = base + (enabled ? projection * tint : vec3(0.0));
    if (displayMode == 1) result = inside > 0.0 ? vec3(uv, 0.0) : vec3(0.0);
    if (displayMode == 2) result = vec3(inside);
    if (displayMode == 3) result = vec3(inside * visible);
    if (splitView != 0 && displayMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    // The default framebuffer uses GL_FRAMEBUFFER_SRGB, so write linear RGB.
    color = vec4(result, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevProjectedTexture67App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _depthProgram = MakeShaderProgram(PCF42::depthVertex, PCF42::depthFragment);
            _sceneProgram = MakeShaderProgram(ProjectedTextureTutorial67::sceneVertex, ProjectedTextureTutorial67::sceneFragment);
            if (!Tutorial::UploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::PositionNormal,
                                          _meshArray, _vertices, _indices, _indexCount))
                return false;
            Tutorial::UploadTexture(_pattern, Sandbox::Patterns::Projector(),
                                    {.colorSpace = Render::TextureColorSpace::SRGB, .mipmaps = true,
                                     .wrapS = GL_CLAMP_TO_EDGE, .wrapT = GL_CLAMP_TO_EDGE});
            _depthMap.Create(shadowSize);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animate)
            {
                _time += deltaTime;
            }
        }

        void onRender() override
        {
            const auto& objects = Sandbox::Scenes::ProjectorScene();

            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }

            const glm::vec3 projectorPosition(
                _settings.projectorPosition.x + (_settings.animate ? std::sin(_time * 0.5f) * 1.5f : 0.0f),
                _settings.projectorPosition.y,
                _settings.projectorPosition.z
            );
            const auto projectorViewProjection = glm::perspective(
                glm::radians(_settings.fov),
                1.0f,
                0.2f,
                25.0f
            ) * glm::lookAt(projectorPosition, glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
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
            _depthMap.Bind();
            OpenGL::Commands::Viewport(0, 0, shadowSize, shadowSize);
            glClear(GL_DEPTH_BUFFER_BIT);
            _depthProgram.Bind();
            _depthProgram.SetUniform("lightViewProjection", projectorViewProjection);
            _meshArray.Bind();
            Tutorial::DrawTintedScene(_depthProgram, objects, _indexCount);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glClearColor(0.025f, 0.035f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _sceneProgram.Bind();
            _sceneProgram.SetUniform("viewProjection", viewProjection);
            _sceneProgram.SetUniform("projectorViewProjection", projectorViewProjection);
            _sceneProgram.SetUniform("projectorPosition", projectorPosition);
            _sceneProgram.SetUniform("projectedTexture", 0);
            _sceneProgram.SetUniform("projectorDepth", 1);
            _sceneProgram.SetUniform("intensity", _settings.intensity);
            _sceneProgram.SetUniform("depthBias", _settings.bias);
            _sceneProgram.SetUniform("projectionEnabled", _settings.enabled);
            _sceneProgram.SetUniform("useOcclusion", _settings.occlusion);
            _sceneProgram.SetUniform("displayMode", _settings.displayMode);
            _sceneProgram.SetUniform("splitView", _settings.splitView);
            _sceneProgram.SetUniform("screenWidth", float(width()));
            _pattern.Bind(0);
            glBindTextureUnit(1, _depthMap.Texture());
            _meshArray.Bind();
            Tutorial::DrawTintedScene(_sceneProgram, objects, _indexCount);
        }

        void onDebugUI() override
        {
            Sandbox::UI::DrawProjectedTexture(_settings);
        }

        void onCleanup() override
        {
            _depthMap.Destroy();
            _pattern.Destroy();
            _meshArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _depthProgram.Destroy();
            _sceneProgram.Destroy();
        }

    private:
        static constexpr int shadowSize = 1024;
        Camera _camera
        {
            glm::vec3(6.0f, 4.5f, 10.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -120.0f,
            -19.0f,
            4.0f,
            0.12f
        };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::ShaderProgram _depthProgram;
        Render::OpenGL::ShaderProgram _sceneProgram;
        Render::OpenGL::Texture2D _pattern;
        PCF42::ShadowMap _depthMap;
        Sandbox::UI::ProjectedTextureSettings _settings;
        uint32_t _indexCount{};
        float _time{};
    };
}

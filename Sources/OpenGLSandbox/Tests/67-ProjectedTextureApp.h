#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Assets/Image.h"
#include "Core/Data.h"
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
            createGeometry();
            createPattern();
            _depthMap.Create(shadowSize);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
            {
                _time += deltaTime;
            }
        }

        void onRender() override
        {
            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }

            const glm::vec3 projectorPosition(
                _projectorPosition.x + (_animate ? std::sin(_time * 0.5f) * 1.5f : 0.0f),
                _projectorPosition.y,
                _projectorPosition.z
            );
            const auto projectorViewProjection = glm::perspective(
                glm::radians(_fov),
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
            drawScene(_depthProgram);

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
            _sceneProgram.SetUniform("intensity", _intensity);
            _sceneProgram.SetUniform("depthBias", _bias);
            _sceneProgram.SetUniform("projectionEnabled", _enabled);
            _sceneProgram.SetUniform("useOcclusion", _occlusion);
            _sceneProgram.SetUniform("displayMode", _displayMode);
            _sceneProgram.SetUniform("splitView", _splitView);
            _sceneProgram.SetUniform("screenWidth", float(width()));
            _pattern.Bind(0);
            glBindTextureUnit(1, _depthMap.Texture());
            _meshArray.Bind();
            drawScene(_sceneProgram);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 330.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 67: Projected textures");
            const char* modes[] = { "Projection", "Projected UV", "Projector frustum", "Depth visibility" };
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Enable projector", &_enabled);
            ImGui::Checkbox("Depth occlusion", &_occlusion);
            ImGui::Checkbox("Split: no projection | projection", &_splitView);
            ImGui::Checkbox("Animate projector", &_animate);
            ImGui::SliderFloat("Projector X", &_projectorPosition.x, -5.0f, 5.0f);
            ImGui::SliderFloat("Projector height", &_projectorPosition.y, 1.0f, 8.0f);
            ImGui::SliderFloat("Projector distance", &_projectorPosition.z, 1.0f, 9.0f);
            ImGui::SliderFloat("Field of view", &_fov, 20.0f, 90.0f, "%.0f deg");
            ImGui::SliderFloat("Intensity", &_intensity, 0.0f, 3.0f);
            ImGui::SliderFloat("Depth bias", &_bias, 0.0f, 0.01f, "%.4f");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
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
        void createPattern()
        {
            constexpr int size = 512;
            constexpr float pi = 3.14159265358979323846f;
            auto image = Assets::MakeEmptyImage(size, size, 4);
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    const float u = (float(x) + 0.5f) / size;
                    const float v = (float(y) + 0.5f) / size;
                    const float dx = u - 0.5f;
                    const float dy = v - 0.5f;
                    const float radius = std::sqrt(dx * dx + dy * dy);
                    const bool grid = (x % 64 < 3) || (y % 64 < 3);
                    const bool ring = std::abs(radius - 0.32f) < 0.012f || std::abs(radius - 0.17f) < 0.009f;
                    const bool cross = (std::abs(dx) < 0.01f || std::abs(dy) < 0.01f) && radius < 0.39f;
                    const float fade = std::clamp((0.49f - std::max(std::abs(dx), std::abs(dy))) * 25.0f, 0.0f, 1.0f);
                    const float wave = 0.5f + 0.5f * std::cos(2.0f * pi * (u + v));
                    glm::vec3 rgb = glm::vec3(0.20f + 0.55f * u, 0.22f + 0.48f * v, 0.20f + 0.50f * wave);
                    if (grid || ring || cross)
                    {
                        rgb = glm::vec3(1.0f, 0.95f, 0.72f);
                    }
                    rgb *= fade;
                    auto* pixel = image.pixels.get() + (y * size + x) * 4;
                    pixel[0] = static_cast<uint8_t>(std::clamp(rgb.r, 0.0f, 1.0f) * 255.0f);
                    pixel[1] = static_cast<uint8_t>(std::clamp(rgb.g, 0.0f, 1.0f) * 255.0f);
                    pixel[2] = static_cast<uint8_t>(std::clamp(rgb.b, 0.0f, 1.0f) * 255.0f);
                    pixel[3] = 255;
                }
            }
            _pattern.Create();
            Render::OpenGL::TextureDesc desc;
            desc.colorSpace = Render::TextureColorSpace::SRGB;
            _pattern.Upload(image, desc);
            glTextureParameteri(_pattern.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTextureParameteri(_pattern.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_pattern.NativeHandle(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_pattern.NativeHandle(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }

        void drawObject(Render::OpenGL::ShaderProgram& program, const glm::vec3& position, const glm::vec3& scale, const glm::vec3& tint)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::scale(model, scale);
            program.SetUniform("model", model);
            program.SetUniform("tint", tint);
            Render::OpenGL::Commands::DrawIndexed(
                Render::PrimitiveType::Triangles,
                _indexCount,
                Render::DataType::UInt
            );
        }

        void drawScene(Render::OpenGL::ShaderProgram& program)
        {
            drawObject(program, { 0.0f, -1.15f, 0.0f }, { 5.0f, 0.15f, 5.0f }, { 0.70f, 0.70f, 0.70f });
            drawObject(program, { 0.0f, 1.4f, -4.1f }, { 5.0f, 2.6f, 0.15f }, { 0.78f, 0.78f, 0.78f });
            drawObject(program, { -0.8f, -0.15f, -1.25f }, { 0.8f, 0.85f, 0.65f }, { 0.82f, 0.68f, 0.55f });
            drawObject(program, { 1.4f, -0.45f, -2.35f }, { 0.55f, 0.55f, 0.55f }, { 0.50f, 0.72f, 0.85f });
        }

        void createGeometry()
        {
            using namespace Render;
            using Deferred35::Vertex;
            const std::array<glm::vec3, 6> normals =
            {{
                { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 },
                { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }
            }};
            const std::array<glm::vec3, 6> tangents =
            {{
                { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, 1 },
                { 0, 0, 1 }, { 1, 0, 0 }, { 1, 0, 0 }
            }};
            const std::array<glm::vec2, 4> uvs = {{{ 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 }}};
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face];
                const auto u = tangents[face];
                const auto v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = { n - u - v, n + u - v, n + u + v, n - u + v };
                const auto first = static_cast<uint32_t>(vertices.size());
                for (size_t i = 0; i < corners.size(); ++i)
                {
                    vertices.push_back({ corners[i], n, uvs[i] });
                }
                indices.insert(indices.end(), { first, first + 1, first + 2, first, first + 2, first + 3 });
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _vertices.Create();
            _vertices.Storage(Core::MakeData(vertices));
            _indices.Create();
            _indices.Storage(Core::MakeData(indices));
            _meshArray.Create();
            _meshArray.AttachVertices(0, _vertices, sizeof(Vertex));
            _meshArray.AttachIndices(_indices);
            _meshArray.Attribute({ 0, 3, DataType::Float, false, offsetof(Vertex, position) });
            _meshArray.Attribute({ 1, 3, DataType::Float, false, offsetof(Vertex, normal) });
        }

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
        glm::vec3 _projectorPosition{ 2.5f, 4.0f, 5.0f };
        uint32_t _indexCount{};
        float _fov{ 48.0f };
        float _intensity{ 1.5f };
        float _bias{ 0.0015f };
        float _time{};
        int _displayMode{};
        bool _enabled{ true };
        bool _occlusion{ true };
        bool _splitView{};
        bool _animate{};
    };
}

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
#include "Core/Data.h"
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
            createGeometry();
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
            if (_animate)
            {
                _angle += deltaTime * 0.5f;
            }
        }

        void onRender() override
        {
            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            const float azimuth = glm::radians(_lightAzimuth);
            const float elevation = glm::radians(_lightElevation);
            const glm::vec3 toLight = glm::normalize(glm::vec3(
                std::cos(elevation) * std::cos(azimuth),
                std::sin(elevation),
                std::cos(elevation) * std::sin(azimuth)
            ));
            const auto lightViewProjection = glm::ortho(-_extent, _extent, -_extent, _extent, 0.1f, 35.0f)
                * glm::lookAt(toLight * 15.0f, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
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
            drawFloor(_depthProgram);
            if (_frontFaceCulling)
            {
                glEnable(GL_CULL_FACE);
                glCullFace(GL_FRONT);
            }
            drawCubes(_depthProgram);
            if (_frontFaceCulling)
            {
                glCullFace(GL_BACK);
                glDisable(GL_CULL_FACE);
            }

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glClearColor(0.035f, 0.050f, 0.075f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            if (_viewMode == 4)
            {
                glDisable(GL_DEPTH_TEST);
                glBindTextureUnit(1, _shadowMap.Texture());
                glBindSampler(1, _rawDepthSampler);
                _previewProgram.Bind();
                _previewProgram.SetUniform("depthMap", 1);
                _previewProgram.SetUniform("previewMin", _previewMin);
                _previewProgram.SetUniform("previewMax", _previewMax);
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
            _sceneProgram.SetUniform("depthBias", _bias);
            _sceneProgram.SetUniform("slopeBias", _slopeBias);
            _sceneProgram.SetUniform("pcfRadius", _pcfRadius);
            _sceneProgram.SetUniform("screenWidth", float(width()));
            _sceneProgram.SetUniform("usePCF", _pcf);
            _sceneProgram.SetUniform("viewMode", _viewMode);
            _meshArray.Bind();
            drawFloor(_sceneProgram);
            drawCubes(_sceneProgram);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(460.0f, 350.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Shadow Mapping");
            ImGui::PushItemWidth(200.0f);
            const char* modes[] = { "Scene", "Shadow visibility", "Light frustum coverage", "Split: hard | PCF", "Light depth map" };
            ImGui::Combo("View", &_viewMode, modes, IM_ARRAYSIZE(modes));
            if (_viewMode == 4)
            {
                ImGui::SliderFloat("Preview min", &_previewMin, 0.0f, 0.99f, "%.2f");
                ImGui::SliderFloat("Preview max", &_previewMax, 0.01f, 1.0f, "%.2f");
                _previewMax = std::max(_previewMax, _previewMin + 0.01f);
            }
            ImGui::SliderFloat("Depth bias", &_bias, 0.0f, 0.02f, "%.4f");
            ImGui::Checkbox("Slope-scaled bias", &_slopeBias);
            ImGui::Checkbox("PCF 3x3", &_pcf);
            ImGui::SliderFloat("PCF radius (texels)", &_pcfRadius, 0.0f, 3.0f, "%.1f");
            ImGui::Checkbox("Front-face cull (cubes)", &_frontFaceCulling);
            ImGui::SliderFloat("Light frustum half-size", &_extent, 2.0f, 12.0f, "%.1f");
            ImGui::SliderFloat("Light azimuth", &_lightAzimuth, -180.0f, 180.0f, "%.0f deg");
            ImGui::SliderFloat("Light elevation", &_lightElevation, 10.0f, 85.0f, "%.0f deg");
            ImGui::Checkbox("Animate cube", &_animate);
            ImGui::Text("Shadow map: %d x %d", shadowSize, shadowSize);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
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
        void drawObject(Render::OpenGL::ShaderProgram& program, const glm::vec3& position, const glm::vec3& scale, const glm::vec3& tint, float angle = 0.0f)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::rotate(model, angle, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, scale);
            program.SetUniform("model", model);
            program.SetUniform("tint", tint);
            Render::OpenGL::Commands::DrawIndexed(
                Render::PrimitiveType::Triangles,
                _indexCount,
                Render::DataType::UInt
            );
        }

        void drawFloor(Render::OpenGL::ShaderProgram& program)
        {
            drawObject(program, { 0.0f, -1.1f, 0.0f }, { 6.0f, 0.1f, 6.0f }, { 0.62f, 0.59f, 0.52f });
        }

        void drawCubes(Render::OpenGL::ShaderProgram& program)
        {
            drawObject(program, { -1.7f, -0.25f, 0.0f }, { 0.65f, 0.75f, 0.65f }, { 0.80f, 0.32f, 0.12f }, _angle);
            drawObject(program, { 0.6f, -0.4f, -1.5f }, { 0.6f, 0.6f, 0.6f }, { 0.14f, 0.48f, 0.80f }, 0.4f);
            drawObject(program, { 1.5f, -0.5f, 1.5f }, { 0.5f, 0.5f, 0.5f }, { 0.25f, 0.73f, 0.38f }, 0.2f);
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
        float _bias{ 0.0015f };
        float _pcfRadius{ 1.0f };
        float _extent{ 6.0f };
        float _lightAzimuth{ 130.0f };
        float _lightElevation{ 50.0f };
        float _angle{};
        float _previewMin{ 0.2f };
        float _previewMax{ 0.7f };
        int _viewMode{};
        bool _slopeBias{ true };
        bool _pcf{ true };
        bool _frontFaceCulling{};
        bool _animate{};
    };
}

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
#include "35-DeferredShadingApp.h"
#include "TestUtils.h"

namespace Eugenix::LearnAdvancedLighting
{
    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
uniform mat4 model;
uniform mat4 viewProjection;
out vec3 worldPosition;
out vec3 worldNormal;

void main()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    gl_Position = viewProjection * world;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
uniform vec3 cameraPosition;
uniform vec3 lightPosition;
uniform float phongExponent;
uniform float blinnMultiplier;
uniform float specularStrength;
uniform float screenWidth;
uniform int viewMode;
uniform int specularOnly;
uniform int showPattern;
uniform int unlit;
out vec4 color;

void main()
{
    if (unlit != 0)
    {
        color = vec4(1.0, 0.9, 0.5, 1.0);
        return;
    }

    vec3 n = normalize(worldNormal);
    vec3 l = normalize(lightPosition - worldPosition);
    vec3 v = normalize(cameraPosition - worldPosition);
    vec3 halfSum = l + v;
    vec3 h = halfSum * inversesqrt(max(dot(halfSum, halfSum), 0.000001));
    vec3 r = reflect(-l, n);
    float ndl = max(dot(n, l), 0.0);
    float ndv = max(dot(n, v), 0.0);
    float rv = dot(r, v);
    float phong = 0.0;
    float blinn = 0.0;
    if (ndl > 0.0 && ndv > 0.0)
    {
        phong = pow(max(rv, 0.0), phongExponent);
        blinn = pow(max(dot(n, h), 0.0), phongExponent * blinnMultiplier);
    }

    vec3 albedo = vec3(0.32, 0.19, 0.09);
    if (showPattern != 0)
    {
        // A procedural floor pattern keeps this lesson independent of assets.
        vec2 tile = floor(worldPosition.xz * 1.6);
        float alternating = mod(tile.x + tile.y, 2.0);
        float grain = 0.90 + 0.10 * sin(worldPosition.x * 32.0 + sin(worldPosition.z * 5.0));
        albedo *= mix(0.76, 1.15, alternating) * grain;
    }
    vec3 base = specularOnly != 0 ? vec3(0.0) : albedo * (0.10 + 0.60 * ndl);
    bool useBlinn = viewMode == 2 || (viewMode == 0 && gl_FragCoord.x >= screenWidth * 0.5);
    float specular = useBlinn ? blinn : phong;
    vec3 result = base + vec3(specular * specularStrength);
    if (viewMode == 3)
    {
        result = vec3(abs(phong - blinn) * specularStrength);
    }
    if (viewMode == 4)
    {
        // Red: light and view are above the surface but R dot V <= 0.
        bool clipped = ndl > 0.0 && ndv > 0.0 && rv <= 0.0;
        result = clipped ? vec3(0.95, 0.06, 0.03) : base;
    }
    if (viewMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    // The sandbox enables GL_FRAMEBUFFER_SRGB for the default framebuffer.
    color = vec4(result, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLAdvancedLightingApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnAdvancedLighting::vertexShader, LearnAdvancedLighting::fragmentShader);
            createGeometry();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animateLight)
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
            const glm::vec3 lightPosition = _lightPosition + glm::vec3(
                _animateLight ? 1.6f * std::sin(_time * 0.6f) : 0.0f,
                0.0f,
                0.0f
            );
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.025f, 0.035f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("cameraPosition", _camera.getCameraPosition());
            _program.SetUniform("lightPosition", lightPosition);
            _program.SetUniform("phongExponent", _phongExponent);
            _program.SetUniform("blinnMultiplier", _blinnMultiplier);
            _program.SetUniform("specularStrength", _specularStrength);
            _program.SetUniform("screenWidth", float(width()));
            _program.SetUniform("viewMode", _viewMode);
            _program.SetUniform("specularOnly", _specularOnly);
            _program.SetUniform("showPattern", _showPattern);
            _meshArray.Bind();

            drawObject({ 0.0f, -0.05f, 0.0f }, { 6.0f, 0.05f, 6.0f }, false);
            drawObject(lightPosition, { 0.075f, 0.075f, 0.075f }, true);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(455.0f, 285.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Advanced Lighting");
            ImGui::PushItemWidth(200.0f);
            const char* modes[] = { "Split: Phong | Blinn-Phong", "Phong", "Blinn-Phong", "Specular difference", "Phong cutoff" };
            ImGui::Combo("View", &_viewMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Phong exponent", &_phongExponent, 1.0f, 64.0f, "%.1f");
            ImGui::SliderFloat("Blinn exponent multiplier", &_blinnMultiplier, 1.0f, 8.0f, "%.1f");
            ImGui::SliderFloat("Specular strength", &_specularStrength, 0.0f, 3.0f, "%.2f");
            ImGui::SliderFloat3("Light position", &_lightPosition.x, -5.0f, 5.0f);
            _lightPosition.y = std::max(_lightPosition.y, 0.1f);
            ImGui::Checkbox("Specular only", &_specularOnly);
            ImGui::Checkbox("Floor pattern", &_showPattern);
            ImGui::Checkbox("Animate light", &_animateLight);
            ImGui::Text("Blinn exponent: %.1f", _phongExponent * _blinnMultiplier);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
        }

        void onCleanup() override
        {
            _meshArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _program.Destroy();
        }

    private:
        void drawObject(const glm::vec3& position, const glm::vec3& scale, bool unlit)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::scale(model, scale);
            _program.SetUniform("model", model);
            _program.SetUniform("unlit", unlit);
            Render::OpenGL::Commands::DrawIndexed(
                Render::PrimitiveType::Triangles,
                _indexCount,
                Render::DataType::UInt
            );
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

        Camera _camera
        {
            glm::vec3(0.0f, 3.4f, 7.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            -26.0f,
            3.0f,
            0.12f
        };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::ShaderProgram _program;
        glm::vec3 _lightPosition{ 0.0f, 1.5f, 0.0f };
        uint32_t _indexCount{};
        float _phongExponent{ 4.0f };
        float _blinnMultiplier{ 4.0f };
        float _specularStrength{ 0.6f };
        float _time{};
        int _viewMode{};
        bool _specularOnly{};
        bool _showPattern{ true };
        bool _animateLight{};
    };
}

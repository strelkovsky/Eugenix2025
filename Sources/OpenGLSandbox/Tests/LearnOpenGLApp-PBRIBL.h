#pragma once

#include <algorithm>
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
#include "TestUtils.h"
#include "LearnOpenGL-IBLResources.h"

namespace Eugenix::LearnPBRIBL
{
    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
    };

    inline constexpr std::string_view vertex = R"glsl(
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

    inline constexpr std::string_view fragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
uniform samplerCube irradianceMap;
uniform samplerCube prefilteredMap;
uniform sampler2D brdfLUT;
uniform float environmentIntensity;
uniform int iblMode;
uniform vec3 cameraPosition;
uniform vec3 albedo;
uniform vec3 lightPosition;
uniform float lightIntensity;
uniform float metallic;
uniform float roughness;
uniform float exposure;
uniform int displayMode;
out vec4 color;
const float PI = 3.14159265359;

vec3 fresnelSchlick(float angle, vec3 f0)
{
    return f0 + (1.0 - f0) * pow(1.0 - angle, 5.0);
}

float distributionGGX(float ndh, float r)
{
    float a = r * r;
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 0.000001);
}

float geometrySchlickGGX(float nd, float r)
{
    float k = (r + 1.0) * (r + 1.0) / 8.0;
    return nd / max(nd * (1.0 - k) + k, 0.00001);
}

void main()
{
    vec3 n = normalize(worldNormal);
    vec3 v = normalize(cameraPosition - worldPosition);
    vec3 toLight = lightPosition - worldPosition;
    float distanceSquared = max(dot(toLight, toLight), 0.01);
    vec3 l = toLight * inversesqrt(distanceSquared);
    vec3 h = normalize(v + l);
    float ndv = max(dot(n, v), 0.0);
    float ndl = max(dot(n, l), 0.0);
    float ndh = max(dot(n, h), 0.0);
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 f = fresnelSchlick(max(dot(h, v), 0.0), f0);
    float d = distributionGGX(ndh, roughness);
    float g = geometrySchlickGGX(ndv, roughness) * geometrySchlickGGX(ndl, roughness);
    vec3 specular = d * g * f / max(4.0 * ndv * ndl, 0.0001);
    vec3 diffuse = (1.0 - f) * (1.0 - metallic) * albedo / PI;
    vec3 direct = (diffuse + specular) * lightIntensity * ndl / distanceSquared;
    vec3 fIbl = f0 + (max(vec3(1.0 - roughness), f0) - f0) * pow(1.0 - ndv, 5.0);
    vec3 irradianceOverPi = texture(irradianceMap, n).rgb;
    vec3 ambientDiffuse = (1.0 - fIbl) * (1.0 - metallic) * irradianceOverPi * albedo;
    vec3 reflection = reflect(-v, n);
    vec3 prefiltered = textureLod(prefilteredMap, reflection, roughness * 4.0).rgb;
    vec2 brdf = texture(brdfLUT, vec2(ndv, roughness)).rg;
    vec3 ambientSpecular = prefiltered * (fIbl * brdf.x + brdf.y);
    vec3 ambient = iblMode == 0 ? vec3(0.0) : ambientDiffuse;
    if (iblMode == 2) ambient += ambientSpecular;
    vec3 result = direct + ambient * environmentIntensity;
    if (displayMode == 1) result = diffuse * lightIntensity * ndl / distanceSquared;
    if (displayMode == 2) result = specular * lightIntensity * ndl / distanceSquared;
    if (displayMode == 3) result = ambientDiffuse * environmentIntensity;
    if (displayMode == 4) result = ambientSpecular * environmentIntensity;
    if (displayMode == 5) result = vec3(metallic, roughness, 0.0);
    if (displayMode != 5) result = vec3(1.0) - exp(-result * exposure);
    color = vec4(result, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLPBRIBLApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnPBRIBL::vertex, LearnPBRIBL::fragment);
            createSphere();
            _wasSeamless = glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS) == GL_TRUE;
            glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
            _ibl.Create();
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
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f
            ) * _camera.CalculateViewMatrix();
            const auto light = _lightPosition + glm::vec3(
                _animateLight ? 3.0f * std::sin(_time * 0.7f) : 0.0f, 0.0f, 0.0f
            );
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.025f, 0.035f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
            _ibl.Bind();
            _program.Bind();
            _program.SetUniform("irradianceMap", 0);
            _program.SetUniform("prefilteredMap", 1);
            _program.SetUniform("brdfLUT", 2);
            _program.SetUniform("environmentIntensity", _environmentIntensity);
            _program.SetUniform("iblMode", _iblMode);
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("cameraPosition", _camera.getCameraPosition());
            _program.SetUniform("lightPosition", light);
            _program.SetUniform("lightIntensity", _lightIntensity);
            _program.SetUniform("albedo", _albedo);
            _program.SetUniform("exposure", _exposure);
            _program.SetUniform("displayMode", _displayMode);
            _array.Bind();
            for (int row = 0; row < 7; ++row)
            {
                for (int column = 0; column < 7; ++column)
                {
                    const glm::vec3 position((column - 3) * 2.0f, (row - 3) * 2.0f, 0.0f);
                    auto model = glm::translate(glm::mat4(1.0f), position);
                    model = glm::scale(model, glm::vec3(0.80f));
                    _program.SetUniform("model", model);
                    _program.SetUniform("metallic", float(row) / 6.0f);
                    _program.SetUniform("roughness", std::max(float(column) / 6.0f, 0.05f));
                    OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
                }
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(420.0f, 270.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: PBR IBL");
            const char* modes[] =
            {
                "Final", "Direct diffuse", "Direct specular",
                "IBL diffuse", "IBL specular", "Metallic / roughness"
            };
            ImGui::Combo("View", &_displayMode, modes, IM_ARRAYSIZE(modes));
            const char* iblModes[] = { "Off", "Diffuse", "Diffuse + specular" };
            ImGui::Combo("Environment", &_iblMode, iblModes, IM_ARRAYSIZE(iblModes));
            ImGui::SliderFloat("IBL intensity", &_environmentIntensity, 0.0f, 3.0f);
            ImGui::ColorEdit3("Albedo (linear)", &_albedo.x);
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 1000.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.05f, 3.0f);
            ImGui::SliderFloat3("Light position", &_lightPosition.x, -15.0f, 15.0f);
            ImGui::Checkbox("Animate light", &_animateLight);
            ImGui::TextUnformatted("Rows: metallic; columns: roughness.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            if (!_wasSeamless) glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
            _ibl.Destroy();
            _array.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _program.Destroy();
        }

    private:
        void createSphere()
        {
            using namespace Render;
            constexpr int rings = 32;
            constexpr int segments = 48;
            constexpr float pi = 3.14159265359f;
            std::vector<LearnPBRIBL::Vertex> vertices;
            std::vector<uint32_t> indices;
            for (int y = 0; y <= rings; ++y)
            {
                for (int x = 0; x <= segments; ++x)
                {
                    const float theta = pi * float(y) / rings;
                    const float phi = 2.0f * pi * float(x) / segments;
                    const glm::vec3 normal(
                        std::sin(theta) * std::cos(phi), std::cos(theta),
                        std::sin(theta) * std::sin(phi)
                    );
                    vertices.push_back({ normal, normal });
                }
            }
            for (int y = 0; y < rings; ++y)
            {
                for (int x = 0; x < segments; ++x)
                {
                    const uint32_t a = static_cast<uint32_t>(y * (segments + 1) + x);
                    const uint32_t b = a + segments + 1;
                    indices.insert(indices.end(), { a, a + 1, b, a + 1, b + 1, b });
                }
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _vertices.Create();
            _vertices.Storage(Core::MakeData(vertices));
            _indices.Create();
            _indices.Storage(Core::MakeData(indices));
            _array.Create();
            _array.AttachVertices(0, _vertices, sizeof(LearnPBRIBL::Vertex));
            _array.AttachIndices(_indices);
            _array.Attribute({ 0, 3, DataType::Float, false, offsetof(LearnPBRIBL::Vertex, position) });
            _array.Attribute({ 1, 3, DataType::Float, false, offsetof(LearnPBRIBL::Vertex, normal) });
        }

        Camera _camera
        {
            glm::vec3(0.0f, 0.0f, 22.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f, 0.0f, 6.0f, 0.12f
        };
        LearnIBL::Resources _ibl;
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _array;
        Render::OpenGL::ShaderProgram _program;
        glm::vec3 _albedo{ 0.5f, 0.035f, 0.02f };
        glm::vec3 _lightPosition{ -5.0f, 6.0f, 10.0f };
        uint32_t _indexCount{};
        float _lightIntensity{ 100.0f };
        float _environmentIntensity{ 1.0f };
        int _iblMode{ 2 };
        bool _wasSeamless{};
        float _exposure{ 1.0f };
        float _time{};
        int _displayMode{};
        bool _animateLight{};
    };
}

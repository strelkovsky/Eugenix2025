#pragma once
#include "GeometryUpload.h"
#include "SandboxCommon/Scenes/Lighting.h"
#include "SandboxCommon/UI/LearnOpenGL/Materials.h"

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
#include "TestUtils.h"

namespace Eugenix::LearnPBRLighting
{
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
    vec3 result = direct + 0.025 * albedo;
    if (displayMode == 1) result = diffuse * lightIntensity * ndl / distanceSquared;
    if (displayMode == 2) result = specular * lightIntensity * ndl / distanceSquared;
    if (displayMode == 3) result = vec3(metallic, roughness, 0.0);
    if (displayMode != 3) result = vec3(1.0) - exp(-result * exposure);
    color = vec4(result, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLPBRLightingApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnPBRLighting::vertex, LearnPBRLighting::fragment);
            if (!Tutorial::UploadGeometry(Geometry::CreateSphere(48, 32, 1.f), Geometry::VertexFormat::PositionNormal,
                                          _array, _vertices, _indices, _indexCount))
                return false;
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animateLight)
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
            const auto light = Sandbox::Scenes::PBRLightPosition(
                _settings.lightPosition, _settings.animateLight, _time);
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
            _program.SetUniform("lightPosition", light);
            _program.SetUniform("lightIntensity", _settings.lightIntensity);
            _program.SetUniform("albedo", _settings.albedo);
            _program.SetUniform("exposure", _settings.exposure);
            _program.SetUniform("displayMode", _settings.displayMode);
            _array.Bind();
            for (const auto& sphere : Sandbox::Scenes::PBRGrid())
            {
                _program.SetUniform("model", sphere.model);
                _program.SetUniform("metallic", sphere.metallic);
                _program.SetUniform("roughness", sphere.roughness);
                OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
            }
        }

        void onDebugUI() override
        {
            Sandbox::UI::DrawPBRLighting(_settings);
        }

        void onCleanup() override
        {
            _array.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _program.Destroy();
        }

    private:
        Camera _camera
        {
            glm::vec3(0.0f, 0.0f, 22.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f, 0.0f, 6.0f, 0.12f
        };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _array;
        Render::OpenGL::ShaderProgram _program;
        Sandbox::UI::PBRLightingSettings _settings;
        uint32_t _indexCount{};
        float _time{};
    };
}

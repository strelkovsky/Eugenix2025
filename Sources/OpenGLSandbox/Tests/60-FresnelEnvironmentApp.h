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
#include "Render/OpenGL/TextureCubemap.h"
#include "Render/OpenGL/VertexArray.h"
#include "56-CubemapConversionApp.h"
#include "TestUtils.h"

namespace Eugenix::FresnelTutorial
{
    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
    };

    inline constexpr std::string_view backgroundVertex = R"glsl(
#version 460 core
out vec2 uv;

void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view backgroundFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform samplerCube environment;
uniform mat4 inverseProjection;
uniform mat4 inverseView;
out vec4 color;

void main()
{
    vec4 point = inverseProjection * vec4(uv * 2.0 - 1.0, 1.0, 1.0);
    vec3 ray = normalize(mat3(inverseView) * (point.xyz / point.w));
    color = vec4(texture(environment, ray).rgb * 0.55, 1.0);
}
)glsl";

    inline constexpr std::string_view objectVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
uniform mat4 viewProjection;
uniform mat4 model;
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

    inline constexpr std::string_view objectFragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
uniform samplerCube environment;
uniform vec3 cameraPosition;
uniform float ior;
uniform int displayMode;
out vec4 color;

void main()
{
    vec3 incident = normalize(worldPosition - cameraPosition);
    vec3 outwardNormal = normalize(worldNormal);
    bool entering = dot(incident, outwardNormal) < 0.0;
    vec3 normal = entering ? outwardNormal : -outwardNormal;
    float eta = entering ? 1.0 / ior : ior;
    float cosTheta = clamp(dot(-incident, normal), 0.0, 1.0);

    vec3 reflected = reflect(incident, normal);
    vec3 refracted = refract(incident, normal, eta);
    bool totalInternalReflection = dot(refracted, refracted) < 0.000001;
    float f0 = (1.0 - ior) / (1.0 + ior);
    f0 *= f0;
    // Equal media have no interface reflection, including at grazing angles.
    float fresnel = abs(ior - 1.0) < 0.0001
        ? 0.0
        : f0 + (1.0 - f0) * pow(1.0 - cosTheta, 5.0);
    if (totalInternalReflection)
    {
        fresnel = 1.0;
    }

    vec3 reflection = texture(environment, reflected).rgb;
    // refract returns zero on total internal reflection; never sample that direction.
    vec3 refraction = totalInternalReflection ? reflection : texture(environment, refracted).rgb;
    vec3 result = mix(refraction, reflection, fresnel);
    if (displayMode == 1) result = reflection;
    if (displayMode == 2) result = refraction;
    if (displayMode == 3) result = vec3(fresnel);
    color = vec4(result, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevFresnel60App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _wasSeamless = glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS) == GL_TRUE;
            _backgroundProgram = MakeShaderProgram(FresnelTutorial::backgroundVertex, FresnelTutorial::backgroundFragment);
            _objectProgram = MakeShaderProgram(FresnelTutorial::objectVertex, FresnelTutorial::objectFragment);
            _screenArray.Create();
            createSphere();
            createEnvironment();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        void onRender() override
        {
            using namespace Render;

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);

            const auto view = _camera.CalculateViewMatrix();
            const auto projection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            );
            _environment.Bind(0);
            glDisable(GL_DEPTH_TEST);
            _backgroundProgram.Bind();
            _backgroundProgram.SetUniform("environment", 0);
            _backgroundProgram.SetUniform("inverseProjection", glm::inverse(projection));
            _backgroundProgram.SetUniform("inverseView", glm::inverse(view));
            _screenArray.Bind();
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);

            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            _objectProgram.Bind();
            _objectProgram.SetUniform("viewProjection", projection * view);
            _objectProgram.SetUniform("model", glm::mat4(1.0f));
            _objectProgram.SetUniform("cameraPosition", _camera.getCameraPosition());
            _objectProgram.SetUniform("environment", 0);
            _objectProgram.SetUniform("ior", _ior);
            _objectProgram.SetUniform("displayMode", _displayMode);
            _sphereArray.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(405.0f, 190.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 60: Fresnel");
            const char* modes[] = { "Fresnel mix", "Reflection", "Refraction", "Fresnel factor" };
            ImGui::SetNextItemWidth(160.0f);
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Material IOR", &_ior, 1.0f, 2.5f, "%.2f");
            const float ratio = (1.0f - _ior) / (1.0f + _ior);
            ImGui::Text("Normal-incidence reflectance F0: %.3f", ratio * ratio);
            ImGui::TextUnformatted("White = reflection, black = refraction.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            if (!_wasSeamless)
            {
                glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
            }
            _sphereArray.Destroy();
            _screenArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _environment.Destroy();
            _objectProgram.Destroy();
            _backgroundProgram.Destroy();
        }

    private:
        void createSphere()
        {
            using namespace Render;
            constexpr int rings = 48;
            constexpr int segments = 64;
            constexpr float pi = 3.14159265358979323846f;
            std::vector<FresnelTutorial::Vertex> vertices;
            std::vector<uint32_t> indices;
            for (int y = 0; y <= rings; ++y)
            {
                for (int x = 0; x <= segments; ++x)
                {
                    const float theta = pi * float(y) / rings;
                    const float phi = 2.0f * pi * float(x) / segments;
                    const glm::vec3 normal(
                        std::sin(theta) * std::cos(phi),
                        std::cos(theta),
                        std::sin(theta) * std::sin(phi)
                    );
                    vertices.push_back({ normal * 1.6f, normal });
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
            _sphereArray.Create();
            _sphereArray.AttachVertices(0, _vertices, sizeof(FresnelTutorial::Vertex));
            _sphereArray.AttachIndices(_indices);
            _sphereArray.Attribute({ 0, 3, DataType::Float, false, offsetof(FresnelTutorial::Vertex, position) });
            _sphereArray.Attribute({ 1, 3, DataType::Float, false, offsetof(FresnelTutorial::Vertex, normal) });
        }

        void createEnvironment()
        {
            constexpr int size = 128;
            std::array<Assets::ImageData, 6> images;
            for (int face = 0; face < 6; ++face)
            {
                images[face] = Assets::MakeEmptyImage(size, size, 4);
                for (int y = 0; y < size; ++y)
                {
                    const float t = 2.0f * (float(y) + 0.5f) / size - 1.0f;
                    for (int x = 0; x < size; ++x)
                    {
                        const float s = 2.0f * (float(x) + 0.5f) / size - 1.0f;
                        const auto direction = CubemapConversionTutorial::FaceDirection(face, s, t);
                        const float longitude = std::atan2(direction.z, direction.x);
                        const float latitude = std::asin(std::clamp(direction.y, -1.0f, 1.0f));
                        const float band = 0.35f + 0.65f * std::pow(0.5f + 0.5f * std::cos(longitude * 8.0f), 5.0f);
                        const float rings = 0.65f + 0.35f * std::pow(0.5f + 0.5f * std::cos(latitude * 10.0f), 5.0f);
                        const glm::vec3 gradient = glm::vec3(0.5f) + 0.5f * direction;
                        const glm::vec3 tint = glm::vec3(0.22f, 0.25f, 0.35f) + gradient * 0.65f;
                        const glm::vec3 color = tint * band * rings;
                        auto* pixel = images[face].pixels.get() + (y * size + x) * 4;
                        pixel[0] = static_cast<uint8_t>(std::clamp(color.r, 0.0f, 1.0f) * 255.0f);
                        pixel[1] = static_cast<uint8_t>(std::clamp(color.g, 0.0f, 1.0f) * 255.0f);
                        pixel[2] = static_cast<uint8_t>(std::clamp(color.b, 0.0f, 1.0f) * 255.0f);
                        pixel[3] = 255;
                    }
                }
            }
            _environment.Create();
            _environment.Storage(images);
            _environment.Update(images);
            glTextureParameteri(_environment.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_environment.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_environment.NativeHandle(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_environment.NativeHandle(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_environment.NativeHandle(), GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        }

        Camera _camera
        {
            glm::vec3(0.0f, 0.0f, 6.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            0.0f,
            3.0f,
            0.12f
        };
        Render::OpenGL::VertexArray _sphereArray;
        Render::OpenGL::VertexArray _screenArray;
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::TextureCubemap _environment;
        Render::OpenGL::ShaderProgram _objectProgram;
        Render::OpenGL::ShaderProgram _backgroundProgram;
        uint32_t _indexCount{};
        float _ior{ 1.52f };
        int _displayMode{};
        bool _wasSeamless{};
    };
}

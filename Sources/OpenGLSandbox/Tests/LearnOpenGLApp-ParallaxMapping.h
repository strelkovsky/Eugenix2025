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
#include "TestUtils.h"

namespace Eugenix::LearnParallaxMapping
{
    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 texCoord;
layout(location = 3) in vec3 tangent;
layout(location = 4) in float handedness;
uniform mat4 model;
uniform mat4 viewProjection;
out vec3 worldPosition;
out vec2 uv;
out vec3 worldNormal;
out vec3 worldTangent;
out float tangentSign;

void main()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    worldTangent = mat3(model) * tangent;
    tangentSign = handedness * sign(determinant(mat3(model)));
    uv = texCoord;
    gl_Position = viewProjection * world;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec2 uv;
in vec3 worldNormal;
in vec3 worldTangent;
in float tangentSign;
uniform sampler2D normalMap;
uniform vec3 cameraPosition;
uniform vec3 lightPosition;
uniform float normalStrength;
uniform float heightScale;
uniform int parallaxMode;
uniform int layerCount;
uniform float screenWidth;
uniform int viewMode;
uniform int showPattern;
out vec4 color;

vec2 parallaxUV(vec2 coord, vec3 viewDirection, vec2 dx, vec2 dy)
{
    if (parallaxMode == 0 || viewDirection.z <= 0.001 ||
        (viewMode == 0 && gl_FragCoord.x < screenWidth * 0.5)) return coord;
    float z = max(viewDirection.z, 0.08);
    vec2 offset = viewDirection.xy / z * heightScale;
    if (parallaxMode == 1)
    {
        return coord - offset * textureGrad(normalMap, coord, dx, dy).a;
    }
    float layerDepth = 1.0 / float(layerCount);
    vec2 delta = offset * layerDepth;
    float depth = 0.0;
    vec2 current = coord;
    float mapDepth = textureGrad(normalMap, current, dx, dy).a;
    for (int i = 0; i < 64 && i < layerCount && depth < mapDepth; ++i)
    {
        current -= delta;
        depth += layerDepth;
        mapDepth = textureGrad(normalMap, current, dx, dy).a;
    }
    if (parallaxMode == 2) return current;
    vec2 previous = current + delta;
    float after = mapDepth - depth;
    float before = textureGrad(normalMap, previous, dx, dy).a - depth + layerDepth;
    float weight = clamp(after / min(after - before, -0.00001), 0.0, 1.0);
    return mix(current, previous, weight);
}

void main()
{
    vec3 n = normalize(worldNormal);
    vec3 t = normalize(worldTangent - n * dot(worldTangent, n));
    vec3 b = tangentSign * normalize(cross(n, t));
    vec3 viewWorld = normalize(cameraPosition - worldPosition);
    vec3 viewTangent = transpose(mat3(t, b, n)) * viewWorld;
    vec2 uvDx = dFdx(uv);
    vec2 uvDy = dFdy(uv);
    vec2 mappedUV = parallaxUV(uv, viewTangent, uvDx, uvDy);
    if (any(lessThan(mappedUV, vec2(0.0))) || any(greaterThan(mappedUV, vec2(1.0)))) discard;
    vec3 sampledNormal = textureGrad(normalMap, mappedUV, uvDx, uvDy).rgb * 2.0 - 1.0;
    sampledNormal.xy *= normalStrength;
    vec3 mappedNormal = normalize(mat3(t, b, n) * normalize(sampledNormal));
    bool useMap = viewMode != 1;
    vec3 shadingNormal = useMap ? mappedNormal : n;
    vec3 l = normalize(lightPosition - worldPosition);
    vec3 v = normalize(cameraPosition - worldPosition);
    vec3 h = normalize(l + v);
    float diffuse = max(dot(shadingNormal, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(shadingNormal, h), 0.0), 32.0) * 0.45 : 0.0;
    vec3 albedo = vec3(0.52, 0.19, 0.075);
    if (showPattern != 0)
    {
        vec2 cell = fract(mappedUV * vec2(4.0, 4.0));
        float mortar = step(min(min(cell.x, 1.0-cell.x), min(cell.y, 1.0-cell.y)), 0.055);
        albedo = mix(albedo, vec3(0.20, 0.18, 0.15), mortar);
    }
    vec3 result = albedo * (0.12 + 0.85 * diffuse) + vec3(specular);
    if (viewMode == 3) result = sampledNormal * 0.5 + 0.5;
    if (viewMode == 4) result = mappedNormal * 0.5 + 0.5;
    if (viewMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(result, 1.0);
}
)glsl";

    struct Vertex
    {
        glm::vec3 position;
        glm::vec3 normal;
        glm::vec2 uv;
        glm::vec3 tangent;
        float handedness;
    };
}

namespace Eugenix
{
    class LearnOpenGLParallaxMappingApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnParallaxMapping::vertexShader, LearnParallaxMapping::fragmentShader);
            createGeometry();
            createNormalMap();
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
            auto model = glm::rotate(glm::mat4(1.0f), glm::radians(_rotation), glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, glm::vec3(1.3f, 1.0f, 1.0f));
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f
            ) * _camera.CalculateViewMatrix();
            const auto light = _lightPosition + glm::vec3(
                _animateLight ? 1.5f * std::sin(_time) : 0.0f, 0.0f, 0.0f
            );

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.025f, 0.035f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glBindSampler(0, 0);
            glBindTextureUnit(0, _normalMap);
            _program.Bind();
            _program.SetUniform("model", model);
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("normalMap", 0);
            _program.SetUniform("cameraPosition", _camera.getCameraPosition());
            _program.SetUniform("lightPosition", light);
            _program.SetUniform("normalStrength", _normalStrength);
            _program.SetUniform("heightScale", _heightScale);
            _program.SetUniform("parallaxMode", _parallaxMode);
            _program.SetUniform("layerCount", _layerCount);
            _program.SetUniform("screenWidth", float(width()));
            _program.SetUniform("viewMode", _viewMode);
            _program.SetUniform("showPattern", _showPattern);
            _array.Bind();
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 6);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 300.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Parallax Mapping");
            ImGui::PushItemWidth(200.0f);
            const char* modes[] =
            {
                "Split: no parallax | parallax", "Flat normal", "Normal map",
                "Tangent-space normal", "World-space normal"
            };
            ImGui::Combo("View", &_viewMode, modes, IM_ARRAYSIZE(modes));
            const char* parallaxModes[] = { "Off", "Basic", "Steep", "Occlusion" };
            ImGui::Combo("Parallax", &_parallaxMode, parallaxModes, IM_ARRAYSIZE(parallaxModes));
            ImGui::SliderFloat("Height scale", &_heightScale, 0.0f, 0.15f, "%.3f");
            ImGui::SliderInt("Layers", &_layerCount, 8, 64);
            ImGui::SliderFloat("Normal strength", &_normalStrength, 0.0f, 2.0f, "%.2f");
            ImGui::SliderFloat("Surface rotation", &_rotation, -60.0f, 60.0f, "%.1f deg");
            ImGui::SliderFloat3("Light position", &_lightPosition.x, -4.0f, 4.0f);
            ImGui::Checkbox("Show color pattern", &_showPattern);
            ImGui::Checkbox("Animate light", &_animateLight);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
        }

        void onCleanup() override
        {
            glDeleteTextures(1, &_normalMap);
            _array.Destroy();
            _vertices.Destroy();
            _program.Destroy();
        }

    private:
        void createGeometry()
        {
            using namespace Render;
            using LearnParallaxMapping::Vertex;
            const std::array<glm::vec3, 4> p = {{{ -2, -2, 0 }, { 2, -2, 0 }, { 2, 2, 0 }, { -2, 2, 0 }}};
            const std::array<glm::vec2, 4> uv = {{{ 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 }}};
            const std::array<int, 6> indices = {{ 0, 1, 2, 0, 2, 3 }};
            std::vector<Vertex> vertices;
            for (size_t i = 0; i < indices.size(); i += 3)
            {
                const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
                const auto edge1 = p[b] - p[a];
                const auto edge2 = p[c] - p[a];
                const auto duv1 = uv[b] - uv[a];
                const auto duv2 = uv[c] - uv[a];
                const float inverseDeterminant = 1.0f / (duv1.x * duv2.y - duv1.y * duv2.x);
                const auto tangent = glm::normalize(
                    (edge1 * duv2.y - edge2 * duv1.y) * inverseDeterminant
                );
                const auto bitangent = (edge2 * duv1.x - edge1 * duv2.x) * inverseDeterminant;
                const glm::vec3 normal(0, 0, 1);
                const float sign = glm::dot(glm::cross(normal, tangent), bitangent) < 0.0f ? -1.0f : 1.0f;
                for (int j = 0; j < 3; ++j)
                {
                    const int index = indices[i + j];
                    vertices.push_back({ p[index], normal, uv[index], tangent, sign });
                }
            }
            _vertices.Create();
            _vertices.Storage(Core::MakeData(vertices));
            _array.Create();
            _array.AttachVertices(0, _vertices, sizeof(Vertex));
            _array.Attribute({ 0, 3, DataType::Float, false, offsetof(Vertex, position) });
            _array.Attribute({ 1, 3, DataType::Float, false, offsetof(Vertex, normal) });
            _array.Attribute({ 2, 2, DataType::Float, false, offsetof(Vertex, uv) });
            _array.Attribute({ 3, 3, DataType::Float, false, offsetof(Vertex, tangent) });
            _array.Attribute({ 4, 1, DataType::Float, false, offsetof(Vertex, handedness) });
        }

        void createNormalMap()
        {
            constexpr int size = 256;
            std::vector<uint8_t> pixels(size * size * 4);
            auto height = [](float u, float v)
            {
                constexpr float tau = 6.28318530718f;
                return 0.018f * (std::cos(tau * 4.0f * u) + std::cos(tau * 4.0f * v))
                    + 0.003f * std::sin(tau * 20.0f * u) * std::sin(tau * 16.0f * v);
            };
            const float step = 1.0f / size;
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    const float u = (float(x) + 0.5f) * step;
                    const float v = (float(y) + 0.5f) * step;
                    const float du = (height(u + step, v) - height(u - step, v)) / (2.0f * step);
                    const float dv = (height(u, v + step) - height(u, v - step)) / (2.0f * step);
                    const auto normal = glm::normalize(glm::vec3(-du, -dv, 1.0f));
                    const size_t index = size_t(y * size + x) * 4;
                    for (int channel = 0; channel < 3; ++channel)
                    {
                        const float value = std::clamp(normal[channel] * 0.5f + 0.5f, 0.0f, 1.0f);
                        pixels[index + channel] = static_cast<uint8_t>(value * 255.0f + 0.5f);
                    }
                    // Alpha stores depth (zero is closest to the viewer).
                    const float normalizedHeight = std::clamp((height(u, v) + 0.039f) / 0.078f, 0.0f, 1.0f);
                    pixels[index + 3] = static_cast<uint8_t>((1.0f - normalizedHeight) * 255.0f + 0.5f);
                }
            }
            glCreateTextures(GL_TEXTURE_2D, 1, &_normalMap);
            glTextureStorage2D(_normalMap, 9, GL_RGBA8, size, size);
            glTextureSubImage2D(_normalMap, 0, 0, 0, size, size, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            glGenerateTextureMipmap(_normalMap);
            glTextureParameteri(_normalMap, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTextureParameteri(_normalMap, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_normalMap, GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTextureParameteri(_normalMap, GL_TEXTURE_WRAP_T, GL_REPEAT);
        }

        Camera _camera
        {
            glm::vec3(0.0f, 0.0f, 7.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            0.0f,
            4.0f,
            0.12f
        };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::VertexArray _array;
        Render::OpenGL::ShaderProgram _program;
        GLuint _normalMap{};
        glm::vec3 _lightPosition{ -1.5f, 1.5f, 3.0f };
        float _normalStrength{ 1.0f };
        float _heightScale{ 0.06f };
        int _parallaxMode{ 3 };
        int _layerCount{ 32 };
        float _rotation{ 15.0f };
        float _time{};
        int _viewMode{};
        bool _showPattern{ true };
        bool _animateLight{ true };
    };
}

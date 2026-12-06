#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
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
#include "46-SSAODepthApp.h"
#include "TestUtils.h"

namespace Eugenix::SSAOVideo62
{
    inline constexpr std::string_view aoFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D depthMap;
uniform sampler2D normalMap;
uniform sampler2D noiseMap;
uniform mat4 projection;
uniform mat4 inverseProjection;
uniform vec3 kernel[64];
uniform float radius;
uniform float bias;
uniform float distanceScale;
uniform float occlusionScale;
out float ao;

vec3 reconstructPosition(vec2 coord, float depth)
{
    vec4 clip = vec4(coord * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 position = inverseProjection * clip;
    return position.xyz / position.w;
}

void main()
{
    float centerDepth = texture(depthMap, uv).r;
    if (centerDepth >= 1.0)
    {
        ao = 1.0;
        return;
    }
    vec3 position = reconstructPosition(uv, centerDepth);
    float viewDepth = max(-position.z, 0.0001);
    vec3 normal = normalize(texture(normalMap, uv).xyz);
    vec2 noiseScale = vec2(textureSize(depthMap, 0)) / 4.0;
    vec2 rotation = texture(noiseMap, uv * noiseScale).rg * 2.0 - 1.0;
    rotation = length(rotation) > 0.001 ? normalize(rotation) : vec2(1.0, 0.0);
    vec3 reference = abs(normal.z) < 0.999 ? vec3(0, 0, 1) : vec3(0, 1, 0);
    vec3 tangent = normalize(cross(reference, normal));
    vec3 bitangent = cross(normal, tangent);
    vec3 rotatedTangent = tangent * rotation.x + bitangent * rotation.y;
    mat3 tbn = mat3(rotatedTangent, cross(normal, rotatedTangent), normal);

    float sum = 0.0;
    for (int i = 0; i < 64; ++i)
    {
        vec3 sampleVector = tbn * kernel[i];
        vec2 projectionScale = vec2(projection[0][0], projection[1][1]) * 0.5;
        vec2 sampleUV = uv + sampleVector.xy * projectionScale * radius / viewDepth;
        if (any(lessThan(sampleUV, vec2(0.0))) || any(greaterThan(sampleUV, vec2(1.0))))
        {
            sum += 1.0;
            continue;
        }
        float neighborDepth = texture(depthMap, sampleUV).r;
        if (neighborDepth >= 1.0)
        {
            sum += 1.0;
            continue;
        }
        float neighborViewDepth = -reconstructPosition(sampleUV, neighborDepth).z;
        float distance = max(viewDepth - neighborViewDepth - bias, 0.0) / distanceScale;
        float occlusion = occlusionScale * max(distance * (2.0 - distance), 0.0);
        sum += 1.0 / (1.0 + occlusion * occlusion);
    }
    ao = clamp(sum / 64.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view finalFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D depthMap;
uniform sampler2D normalMap;
uniform sampler2D albedoMap;
uniform sampler2D rawAO;
uniform sampler2D filteredAO;
uniform mat4 view;
uniform int displayMode;
uniform float intensity;
uniform float screenWidth;
out vec4 color;

void main()
{
    if (texture(depthMap, uv).r >= 1.0)
    {
        color = vec4(0.035, 0.05, 0.075, 1.0);
        return;
    }
    float raw = texture(rawAO, uv).r;
    float filtered = texture(filteredAO, uv).r;
    if (displayMode == 2 || displayMode == 3)
    {
        color = vec4(vec3(displayMode == 2 ? raw : filtered), 1.0);
        return;
    }
    vec3 normal = normalize(texture(normalMap, uv).xyz);
    vec3 light = normalize(mat3(view) * normalize(vec3(-0.4, 1.0, 0.5)));
    float diffuse = max(dot(normal, light), 0.0);
    vec3 scene = texture(albedoMap, uv).rgb * (0.50 + 0.45 * diffuse);
    bool enabled = displayMode == 0 || (displayMode == 4 && gl_FragCoord.x >= screenWidth * 0.5);
    vec3 result = scene * (enabled ? mix(1.0, filtered, intensity) : 1.0);
    if (displayMode == 4 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    color = vec4(result, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevSSAOVideo62App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _geometry = MakeShaderProgram(SSAO46::geometryVertex, SSAO46::geometryFragment);
            _ao = MakeShaderProgram(SSAO46::screenVertex, SSAOVideo62::aoFragment);
            _blur = MakeShaderProgram(SSAO46::screenVertex, SSAO46::blurFragment);
            _final = MakeShaderProgram(SSAO46::screenVertex, SSAOVideo62::finalFragment);
            createGeometry();
            createKernelAndNoise();
            _screenArray.Create();
            _targets.Resize(width(), height());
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

        void onResize() override
        {
            _resizePending = true;
        }

        void onRender() override
        {
            using namespace Render;

            if (_resizePending)
            {
                _targets.Resize(width(), height());
                _resizePending = false;
            }
            const auto view = _camera.CalculateViewMatrix();
            const auto projection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            );
            const auto inverseProjection = glm::inverse(projection);
            OpenGL::Commands::Viewport(0, 0, width(), height());

            _targets.Geometry();
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glDisable(GL_CULL_FACE);
            glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _geometry.Bind();
            _geometry.SetUniform("view", view);
            _geometry.SetUniform("projection", projection);
            _meshArray.Bind();
            drawScene();

            glDisable(GL_DEPTH_TEST);
            _screenArray.Bind();
            glBindTextureUnit(0, _targets.Depth());
            glBindTextureUnit(1, _targets.Normal());
            _noise.Bind(2);
            _targets.AO();
            _ao.Bind();
            _ao.SetUniform("depthMap", 0);
            _ao.SetUniform("normalMap", 1);
            _ao.SetUniform("noiseMap", 2);
            _ao.SetUniform("projection", projection);
            _ao.SetUniform("inverseProjection", inverseProjection);
            _ao.SetUniform("radius", _radius);
            _ao.SetUniform("bias", _bias);
            _ao.SetUniform("distanceScale", _distanceScale);
            _ao.SetUniform("occlusionScale", _occlusionScale);
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);

            _targets.Blur();
            _blur.Bind();
            _blur.SetUniform("depthMap", 0);
            _blur.SetUniform("normals", 1);
            _blur.SetUniform("inverseProjection", inverseProjection);
            _blur.SetUniform("radius", _radius);
            glBindTextureUnit(2, _targets.Raw());
            _blur.SetUniform("aoTexture", 2);
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            _final.Bind();
            glBindTextureUnit(2, _targets.Color());
            glBindTextureUnit(3, _targets.Raw());
            glBindTextureUnit(4, _targets.Blurred());
            _final.SetUniform("depthMap", 0);
            _final.SetUniform("normalMap", 1);
            _final.SetUniform("albedoMap", 2);
            _final.SetUniform("rawAO", 3);
            _final.SetUniform("filteredAO", 4);
            _final.SetUniform("view", view);
            _final.SetUniform("displayMode", _displayMode);
            _final.SetUniform("intensity", _intensity);
            _final.SetUniform("screenWidth", float(width()));
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            glEnable(GL_DEPTH_TEST);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(410.0f, 245.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 62: SSAO");
            const char* modes[] = { "SSAO on", "SSAO off", "Raw AO", "Filtered AO", "Split: off | on" };
            ImGui::SetNextItemWidth(160.0f);
            ImGui::Combo("View", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Radius", &_radius, 0.1f, 3.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Depth bias", &_bias, 0.0f, 0.25f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Distance scale", &_distanceScale, 0.1f, 3.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Occlusion scale", &_occlusionScale, 0.1f, 8.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Intensity", &_intensity, 0.0f, 1.0f);
            ImGui::Checkbox("Animate object", &_animate);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            _targets.Destroy();
            _meshArray.Destroy();
            _screenArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _noise.Destroy();
            _geometry.Destroy();
            _ao.Destroy();
            _blur.Destroy();
            _final.Destroy();
        }

    private:
        void createKernelAndNoise()
        {
            using namespace Render;

            std::mt19937 random(62);
            std::uniform_real_distribution<float> distribution(0.0f, 1.0f);
            _ao.Bind();
            for (int i = 0; i < 64; ++i)
            {
                glm::vec3 sample(
                    distribution(random) * 2.0f - 1.0f,
                    distribution(random) * 2.0f - 1.0f,
                    distribution(random)
                );
                if (glm::dot(sample, sample) < 0.000001f)
                {
                    sample = glm::vec3(0.0f, 0.0f, 1.0f);
                }
                const float scale = float(i) / 63.0f;
                sample = glm::normalize(sample) * distribution(random) * (0.1f + 0.9f * scale * scale);
                _ao.SetUniform("kernel[" + std::to_string(i) + "]", sample);
            }
            auto image = Assets::MakeEmptyImage(4, 4, 4);
            for (int i = 0; i < 16; ++i)
            {
                const float angle = distribution(random) * 6.28318530718f;
                auto* pixel = image.pixels.get() + i * 4;
                pixel[0] = static_cast<uint8_t>((std::cos(angle) * 0.5f + 0.5f) * 255.0f);
                pixel[1] = static_cast<uint8_t>((std::sin(angle) * 0.5f + 0.5f) * 255.0f);
                pixel[2] = 0;
                pixel[3] = 255;
            }
            _noise.Create();
            _noise.Upload(
                image,
                { .colorSpace = TextureColorSpace::Linear, .mipLevels = 1, .generateMipmaps = false }
            );
            glTextureParameteri(_noise.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(_noise.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(_noise.NativeHandle(), GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTextureParameteri(_noise.NativeHandle(), GL_TEXTURE_WRAP_T, GL_REPEAT);
        }

        void drawObject(const glm::vec3& position, const glm::vec3& scale, float angle, const glm::vec3& tint)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::rotate(model, angle, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, scale);
            _geometry.SetUniform("model", model);
            _geometry.SetUniform("tint", tint);
            Render::OpenGL::Commands::DrawIndexed(
                Render::PrimitiveType::Triangles,
                _indexCount,
                Render::DataType::UInt
            );
        }

        void drawScene()
        {
            drawObject({ 0.0f, -1.15f, 0.0f }, { 5.0f, 0.15f, 5.0f }, 0.0f, { 0.64f, 0.67f, 0.70f });
            drawObject({ 0.0f, 1.2f, -4.8f }, { 5.0f, 2.2f, 0.15f }, 0.0f, { 0.48f, 0.53f, 0.61f });
            drawObject({ -4.8f, 1.2f, 0.0f }, { 0.15f, 2.2f, 5.0f }, 0.0f, { 0.46f, 0.52f, 0.58f });
            drawObject({ -1.3f, -0.25f, -1.0f }, { 0.7f, 0.75f, 0.7f }, _time * 0.4f, { 0.85f, 0.43f, 0.17f });
            drawObject({ 1.2f, -0.45f, 0.2f }, { 0.55f, 0.55f, 0.55f }, 0.3f, { 0.20f, 0.53f, 0.82f });
            drawObject({ 0.0f, -0.7f, 1.8f }, { 0.3f, 0.3f, 0.3f }, 0.2f, { 0.40f, 0.75f, 0.30f });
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
            glm::vec3(6.0f, 5.0f, 9.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -123.0f,
            -24.0f,
            4.0f,
            0.12f
        };
        SSAO46::Targets _targets;
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::VertexArray _screenArray;
        Render::OpenGL::Texture2D _noise;
        Render::OpenGL::ShaderProgram _geometry;
        Render::OpenGL::ShaderProgram _ao;
        Render::OpenGL::ShaderProgram _blur;
        Render::OpenGL::ShaderProgram _final;
        uint32_t _indexCount{};
        float _time{};
        float _radius{ 1.5f };
        float _bias{ 0.025f };
        float _distanceScale{ 0.8f };
        float _occlusionScale{ 4.0f };
        float _intensity{ 1.0f };
        int _displayMode{ 4 };
        bool _animate{ true };
        bool _resizePending{};
    };
}

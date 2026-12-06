#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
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

namespace Eugenix::HDRTutorial63
{
    inline constexpr std::string_view sceneVertex = R"glsl(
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

    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
uniform vec3 albedo;
uniform float lightIntensity;
uniform int emissive;
out vec4 color;

void main()
{
    if (emissive != 0)
    {
        color = vec4(albedo * lightIntensity, 1.0);
        return;
    }
    const vec3 positions[3] = vec3[3](vec3(-2.2, 1.5, 1.4), vec3(2.2, 1.7, -1.5), vec3(0.0, 3.2, 0.0));
    const vec3 colors[3] = vec3[3](vec3(1.0, 0.35, 0.18), vec3(0.18, 0.40, 1.0), vec3(1.0, 0.90, 0.68));
    vec3 n = normalize(worldNormal);
    vec3 lighting = vec3(0.025);
    for (int i = 0; i < 3; ++i)
    {
        vec3 delta = positions[i] - worldPosition;
        float distanceSquared = dot(delta, delta);
        float diffuse = max(dot(n, normalize(delta)), 0.0);
        lighting += colors[i] * lightIntensity * diffuse / (1.0 + distanceSquared);
    }
    color = vec4(albedo * lighting, 1.0);
}
)glsl";

    inline constexpr std::string_view tileCompute = R"glsl(
#version 460 core
layout(local_size_x = 16, local_size_y = 16) in;
layout(binding = 0) uniform sampler2D hdrImage;
layout(std430, binding = 0) writeonly buffer TileSums { float sums[]; };
shared float values[256];

void main()
{
    ivec2 pixel = ivec2(gl_GlobalInvocationID.xy);
    ivec2 size = textureSize(hdrImage, 0);
    uint localIndex = gl_LocalInvocationIndex;
    float value = 0.0;
    if (all(lessThan(pixel, size)))
    {
        vec3 hdr = max(texelFetch(hdrImage, pixel, 0).rgb, vec3(0.0));
        float luminance = dot(hdr, vec3(0.2126, 0.7152, 0.0722));
        value = log(max(luminance, 0.0001));
    }
    values[localIndex] = value;
    barrier();
    for (uint stride = 128u; stride > 0u; stride >>= 1u)
    {
        if (localIndex < stride)
        {
            values[localIndex] += values[localIndex + stride];
        }
        barrier();
    }
    if (localIndex == 0u)
    {
        sums[gl_WorkGroupID.y * gl_NumWorkGroups.x + gl_WorkGroupID.x] = values[0];
    }
}
)glsl";

    inline constexpr std::string_view averageCompute = R"glsl(
#version 460 core
layout(local_size_x = 256) in;
layout(std430, binding = 0) readonly buffer TileSums { float sums[]; };
layout(std430, binding = 1) writeonly buffer Average { float averageLuminance; };
uniform int tileCount;
uniform int pixelCount;
shared float values[256];

void main()
{
    uint index = gl_LocalInvocationIndex;
    float sum = 0.0;
    for (uint i = index; i < uint(tileCount); i += 256u)
    {
        sum += sums[i];
    }
    values[index] = sum;
    barrier();
    for (uint stride = 128u; stride > 0u; stride >>= 1u)
    {
        if (index < stride)
        {
            values[index] += values[index + stride];
        }
        barrier();
    }
    if (index == 0u)
    {
        averageLuminance = exp(values[0] / float(pixelCount));
    }
}
)glsl";

    inline constexpr std::string_view screenVertex = R"glsl(
#version 460 core
out vec2 uv;

void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view toneFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D hdrImage;
layout(std430, binding = 1) readonly buffer Average { float averageLuminance; };
uniform int method;
uniform float exposure;
uniform int splitView;
uniform int encodeSRGB;
uniform float screenWidth;
out vec4 color;

vec3 linearToSRGB(vec3 value)
{
    vec3 low = value * 12.92;
    vec3 high = 1.055 * pow(max(value, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055;
    return mix(high, low, lessThanEqual(value, vec3(0.0031308)));
}

void main()
{
    vec3 hdr = max(texture(hdrImage, uv).rgb, vec3(0.0));
    bool clampSide = splitView != 0 && gl_FragCoord.x < screenWidth * 0.5;
    vec3 mapped;
    if (method == 0 || clampSide)
    {
        mapped = clamp(hdr * exposure, 0.0, 1.0);
    }
    else if (method == 1)
    {
        vec3 value = hdr * exposure;
        mapped = value / (1.0 + value);
    }
    else if (method == 2)
    {
        mapped = 1.0 - exp(-hdr * exposure);
    }
    else
    {
        float automaticExposure = clamp(0.18 / max(averageLuminance, 0.0001), 0.01, 20.0);
        mapped = 1.0 - exp(-hdr * exposure * automaticExposure);
    }
    if (encodeSRGB != 0)
    {
        mapped = linearToSRGB(mapped);
    }
    if (splitView != 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        mapped = vec3(1.0);
    }
    color = vec4(mapped, 1.0);
}
)glsl";

    inline Render::OpenGL::ShaderProgram MakeComputeProgram(std::string_view source)
    {
        using namespace Render;
        auto stage = CreateStage(source, ShaderStageType::Compute);
        OpenGL::ShaderProgram program;
        try
        {
            program.Create();
            program.AttachStage(stage).Build();
            stage.Destroy();
            return program;
        }
        catch (...)
        {
            stage.Destroy();
            if (program.NativeHandle())
            {
                program.Destroy();
            }
            throw;
        }
    }
}

namespace Eugenix
{
    class OGLDevHDR63App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _sceneProgram = MakeShaderProgram(HDRTutorial63::sceneVertex, HDRTutorial63::sceneFragment);
            _toneProgram = MakeShaderProgram(HDRTutorial63::screenVertex, HDRTutorial63::toneFragment);
            _tileProgram = HDRTutorial63::MakeComputeProgram(HDRTutorial63::tileCompute);
            _averageProgram = HDRTutorial63::MakeComputeProgram(HDRTutorial63::averageCompute);
            createGeometry();
            _screenArray.Create();
            const float initialAverage = 1.0f;
            _average.Create();
            _average.Storage({ &initialAverage, sizeof(initialAverage) });
            resizeTargets(width(), height());
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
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
                resizeTargets(width(), height());
                _resizePending = false;
            }
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();

            glBindFramebuffer(GL_FRAMEBUFFER, _framebuffer);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.015f, 0.020f, 0.035f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _sceneProgram.Bind();
            _sceneProgram.SetUniform("viewProjection", viewProjection);
            _sceneProgram.SetUniform("lightIntensity", _lightIntensity);
            _meshArray.Bind();
            drawScene();

            // Framebuffer writes are available to later texture fetches in this context.
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glBindTextureUnit(0, _hdrColor);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, _tileSums);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, _average.NativeHandle());
            _tileProgram.Bind();
            _tileProgram.SetUniform("hdrImage", 0);
            glDispatchCompute(_groupsX, _groupsY, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
            _averageProgram.Bind();
            _averageProgram.SetUniform("tileCount", static_cast<int>(_groupsX * _groupsY));
            _averageProgram.SetUniform("pixelCount", width() * height());
            glDispatchCompute(1, 1, 1);
            glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

            glDisable(GL_DEPTH_TEST);
            const bool framebufferSRGB = glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;
            glDisable(GL_FRAMEBUFFER_SRGB);
            _toneProgram.Bind();
            _toneProgram.SetUniform("hdrImage", 0);
            _toneProgram.SetUniform("method", _method);
            _toneProgram.SetUniform("exposure", _exposure);
            _toneProgram.SetUniform("splitView", _splitView);
            _toneProgram.SetUniform("encodeSRGB", _encodeSRGB);
            _toneProgram.SetUniform("screenWidth", float(width()));
            _screenArray.Bind();
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            if (framebufferSRGB)
            {
                glEnable(GL_FRAMEBUFFER_SRGB);
            }
            glEnable(GL_DEPTH_TEST);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430.0f, 205.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 63: HDR and tone mapping");
            const char* methods[] = { "Clamp", "Reinhard", "Exposure", "Auto exposure" };
            ImGui::SetNextItemWidth(160.0f);
            ImGui::Combo("Method", &_method, methods, IM_ARRAYSIZE(methods));
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Exposure", &_exposure, 0.05f, 4.0f, "%.2f");
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 60.0f, "%.1f");
            ImGui::Checkbox("Split: clamp | selected", &_splitView);
            ImGui::Checkbox("Encode sRGB output", &_encodeSRGB);
            ImGui::TextUnformatted("Auto exposure uses GPU log-average luminance.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
            destroyTargets();
            _average.Destroy();
            _meshArray.Destroy();
            _screenArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _sceneProgram.Destroy();
            _toneProgram.Destroy();
            _tileProgram.Destroy();
            _averageProgram.Destroy();
        }

    private:
        void resizeTargets(int width, int height)
        {
            if (width <= 0 || height <= 0)
            {
                return;
            }
            GLuint framebuffer = 0;
            GLuint color = 0;
            GLuint depth = 0;
            GLuint tileSums = 0;
            const GLuint groupsX = (static_cast<GLuint>(width) + 15) / 16;
            const GLuint groupsY = (static_cast<GLuint>(height) + 15) / 16;

            glCreateFramebuffers(1, &framebuffer);
            glCreateTextures(GL_TEXTURE_2D, 1, &color);
            glTextureStorage2D(color, 1, GL_RGBA16F, width, height);
            glTextureParameteri(color, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(color, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(color, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(color, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, color, 0);
            glNamedFramebufferDrawBuffer(framebuffer, GL_COLOR_ATTACHMENT0);
            glCreateRenderbuffers(1, &depth);
            glNamedRenderbufferStorage(depth, GL_DEPTH_COMPONENT24, width, height);
            glNamedFramebufferRenderbuffer(framebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
            if (glCheckNamedFramebufferStatus(framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                glDeleteFramebuffers(1, &framebuffer);
                glDeleteTextures(1, &color);
                glDeleteRenderbuffers(1, &depth);
                throw std::runtime_error("Failed to create HDR framebuffer");
            }
            glCreateBuffers(1, &tileSums);
            glNamedBufferStorage(tileSums, static_cast<GLsizeiptr>(groupsX) * groupsY * sizeof(float), nullptr, 0);

            destroyTargets();
            _framebuffer = framebuffer;
            _hdrColor = color;
            _depth = depth;
            _tileSums = tileSums;
            _groupsX = groupsX;
            _groupsY = groupsY;
        }

        void destroyTargets()
        {
            if (_framebuffer)
            {
                glDeleteFramebuffers(1, &_framebuffer);
            }
            if (_hdrColor)
            {
                glDeleteTextures(1, &_hdrColor);
            }
            if (_depth)
            {
                glDeleteRenderbuffers(1, &_depth);
            }
            if (_tileSums)
            {
                glDeleteBuffers(1, &_tileSums);
            }
            _framebuffer = 0;
            _hdrColor = 0;
            _depth = 0;
            _tileSums = 0;
        }

        void drawObject(const glm::vec3& position, const glm::vec3& scale, const glm::vec3& color, bool emissive)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::scale(model, scale);
            _sceneProgram.SetUniform("model", model);
            _sceneProgram.SetUniform("albedo", color);
            _sceneProgram.SetUniform("emissive", emissive);
            Render::OpenGL::Commands::DrawIndexed(
                Render::PrimitiveType::Triangles,
                _indexCount,
                Render::DataType::UInt
            );
        }

        void drawScene()
        {
            drawObject({ 0.0f, -1.15f, 0.0f }, { 5.0f, 0.15f, 5.0f }, { 0.65f, 0.65f, 0.65f }, false);
            drawObject({ 0.0f, 1.2f, -4.8f }, { 5.0f, 2.2f, 0.15f }, { 0.55f, 0.55f, 0.55f }, false);
            drawObject({ -4.8f, 1.2f, 0.0f }, { 0.15f, 2.2f, 5.0f }, { 0.55f, 0.55f, 0.55f }, false);
            drawObject({ -1.3f, -0.25f, -1.0f }, { 0.7f, 0.75f, 0.7f }, { 0.60f, 0.26f, 0.10f }, false);
            drawObject({ 1.2f, -0.45f, 0.2f }, { 0.55f, 0.55f, 0.55f }, { 0.12f, 0.32f, 0.65f }, false);
            drawObject({ -2.2f, 1.5f, 1.4f }, { 0.12f, 0.12f, 0.12f }, { 1.0f, 0.35f, 0.18f }, true);
            drawObject({ 2.2f, 1.7f, -1.5f }, { 0.12f, 0.12f, 0.12f }, { 0.18f, 0.40f, 1.0f }, true);
            drawObject({ 0.0f, 3.2f, 0.0f }, { 0.12f, 0.12f, 0.12f }, { 1.0f, 0.90f, 0.68f }, true);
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
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::Buffer _average;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::VertexArray _screenArray;
        Render::OpenGL::ShaderProgram _sceneProgram;
        Render::OpenGL::ShaderProgram _toneProgram;
        Render::OpenGL::ShaderProgram _tileProgram;
        Render::OpenGL::ShaderProgram _averageProgram;
        GLuint _framebuffer{};
        GLuint _hdrColor{};
        GLuint _depth{};
        GLuint _tileSums{};
        GLuint _groupsX{};
        GLuint _groupsY{};
        uint32_t _indexCount{};
        float _exposure{ 1.0f };
        float _lightIntensity{ 18.0f };
        int _method{ 1 };
        bool _splitView{ true };
        bool _encodeSRGB{ true };
        bool _resizePending{};
    };
}

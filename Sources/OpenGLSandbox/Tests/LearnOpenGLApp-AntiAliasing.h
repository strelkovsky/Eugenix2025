#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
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

namespace Eugenix::LearnAntiAliasing
{
    inline constexpr std::string_view sceneVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
uniform mat4 model;
uniform mat4 viewProjection;
out vec3 localPosition;
out vec3 worldNormal;

void main()
{
    localPosition = position;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    gl_Position = viewProjection * model * vec4(position, 1.0);
}
)glsl";

    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec3 localPosition;
in vec3 worldNormal;
uniform vec3 tint;
uniform int checker;
out vec4 color;

void main()
{
    vec3 n = normalize(worldNormal);
    float light = 0.30 + 0.70 * max(dot(n, normalize(vec3(0.5, 0.8, 1.0))), 0.0);
    vec3 result = tint * light;
    if (checker != 0)
    {
        // High-frequency shader detail demonstrates a limit of ordinary MSAA.
        float pattern = mod(floor(localPosition.x * 36.0) + floor(localPosition.y * 36.0), 2.0);
        result *= mix(0.18, 1.0, pattern);
    }
    color = vec4(result, 1.0);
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

    inline constexpr std::string_view screenFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D singleImage;
uniform sampler2D resolvedImage;
uniform int viewMode;
uniform int hasMSAA;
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
    vec3 singleColor = texture(singleImage, uv).rgb;
    vec3 multiColor = texture(resolvedImage, uv).rgb;
    vec3 result = singleColor;
    if (hasMSAA != 0 && (viewMode == 2 || (viewMode == 0 && gl_FragCoord.x >= screenWidth * 0.5)))
    {
        result = multiColor;
    }
    if (viewMode == 3 && hasMSAA != 0)
    {
        result = clamp(abs(singleColor - multiColor) * 5.0, 0.0, 1.0);
    }
    if (viewMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    color = vec4(linearToSRGB(result), 1.0);
}
)glsl";

    struct Targets
    {
        GLuint singleFramebuffer{};
        GLuint singleColor{};
        GLuint singleDepth{};
        GLuint multisampleFramebuffer{};
        GLuint multisampleColor{};
        GLuint multisampleDepth{};
        GLuint resolveFramebuffer{};
        GLuint resolvedColor{};

        void Destroy()
        {
            glDeleteFramebuffers(1, &singleFramebuffer);
            glDeleteTextures(1, &singleColor);
            glDeleteRenderbuffers(1, &singleDepth);
            glDeleteFramebuffers(1, &multisampleFramebuffer);
            glDeleteTextures(1, &multisampleColor);
            glDeleteRenderbuffers(1, &multisampleDepth);
            glDeleteFramebuffers(1, &resolveFramebuffer);
            glDeleteTextures(1, &resolvedColor);
            *this = {};
        }
    };
}

namespace Eugenix
{
    class LearnOpenGLAntiAliasingApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _supportedSamples = querySamples();
            for (size_t i = 0; i < _supportedSamples.size(); ++i)
            {
                if (_supportedSamples[i] == 4)
                {
                    _sampleIndex = static_cast<int>(i);
                }
            }
            _sceneProgram = MakeShaderProgram(LearnAntiAliasing::sceneVertex, LearnAntiAliasing::sceneFragment);
            _screenProgram = MakeShaderProgram(LearnAntiAliasing::screenVertex, LearnAntiAliasing::screenFragment);
            createGeometry();
            _screenArray.Create();
            resizeTargets();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate)
            {
                _angle += deltaTime * 0.4f;
            }
        }

        void onResize() override
        {
            _resizePending = true;
        }

        void onRender() override
        {
            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            if (_resizePending || !_targets.singleFramebuffer)
            {
                resizeTargets();
                _resizePending = false;
            }
            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(_targetWidth) / float(_targetHeight),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();

            const bool framebufferSRGB = glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;
            const bool multisample = glIsEnabled(GL_MULTISAMPLE) == GL_TRUE;
            const bool sampleShading = glIsEnabled(GL_SAMPLE_SHADING) == GL_TRUE;
            glDisable(GL_FRAMEBUFFER_SRGB);
            glDisable(GL_SAMPLE_SHADING);
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glDisable(GL_CULL_FACE);
            OpenGL::Commands::Viewport(0, 0, _targetWidth, _targetHeight);
            _sceneProgram.Bind();
            _sceneProgram.SetUniform("viewProjection", viewProjection);
            _meshArray.Bind();

            glBindFramebuffer(GL_FRAMEBUFFER, _targets.singleFramebuffer);
            glDisable(GL_MULTISAMPLE);
            drawScene();

            if (!_supportedSamples.empty())
            {
                glBindFramebuffer(GL_FRAMEBUFFER, _targets.multisampleFramebuffer);
                glEnable(GL_MULTISAMPLE);
                drawScene();
                // Resolve only, at the same dimensions; the presentation pass scales afterwards.
                glBlitNamedFramebuffer(
                    _targets.multisampleFramebuffer,
                    _targets.resolveFramebuffer,
                    0, 0, _targetWidth, _targetHeight,
                    0, 0, _targetWidth, _targetHeight,
                    GL_COLOR_BUFFER_BIT,
                    GL_NEAREST
                );
            }

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_MULTISAMPLE);
            _screenProgram.Bind();
            glBindTextureUnit(0, _targets.singleColor);
            glBindTextureUnit(1, _supportedSamples.empty() ? _targets.singleColor : _targets.resolvedColor);
            _screenProgram.SetUniform("singleImage", 0);
            _screenProgram.SetUniform("resolvedImage", 1);
            _screenProgram.SetUniform("viewMode", _viewMode);
            _screenProgram.SetUniform("hasMSAA", !_supportedSamples.empty());
            _screenProgram.SetUniform("screenWidth", float(width()));
            _screenArray.Bind();
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            if (framebufferSRGB)
            {
                glEnable(GL_FRAMEBUFFER_SRGB);
            }
            if (multisample)
            {
                glEnable(GL_MULTISAMPLE);
            }
            if (sampleShading)
            {
                glEnable(GL_SAMPLE_SHADING);
            }
            glEnable(GL_DEPTH_TEST);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 280.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Anti Aliasing");
            const char* views[] = { "Split: 1x | MSAA", "No AA", "MSAA", "Difference x5" };
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            if (_supportedSamples.empty())
            {
                ImGui::TextUnformatted("No common multisample format; showing 1x only.");
            }
            else
            {
                const std::string current = std::to_string(_supportedSamples[_sampleIndex]) + "x";
                if (ImGui::BeginCombo("MSAA samples", current.c_str()))
                {
                    for (int i = 0; i < static_cast<int>(_supportedSamples.size()); ++i)
                    {
                        const std::string label = std::to_string(_supportedSamples[i]) + "x";
                        if (ImGui::Selectable(label.c_str(), i == _sampleIndex))
                        {
                            _sampleIndex = i;
                            _resizePending = true;
                        }
                    }
                    ImGui::EndCombo();
                }
            }
            const char* scales[] = { "Full resolution", "Half resolution", "Quarter resolution" };
            if (ImGui::Combo("Scene resolution", &_resolutionIndex, scales, IM_ARRAYSIZE(scales)))
            {
                _resizePending = true;
            }
            ImGui::Checkbox("Shader checker pattern", &_checker);
            ImGui::Checkbox("Animate rotation", &_animate);
            ImGui::Text("Scene target: %d x %d pixels", _targetWidth, _targetHeight);
            ImGui::TextUnformatted("Nearest scaling exposes individual scene pixels.");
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
            _sceneProgram.Destroy();
            _screenProgram.Destroy();
        }

    private:
        static std::vector<GLint> formatSamples(GLenum target, GLenum format)
        {
            GLint count = 0;
            glGetInternalformativ(target, format, GL_NUM_SAMPLE_COUNTS, 1, &count);
            std::vector<GLint> samples(static_cast<size_t>(std::max(0, count)));
            if (!samples.empty())
            {
                glGetInternalformativ(target, format, GL_SAMPLES, count, samples.data());
            }
            return samples;
        }

        static std::vector<GLint> querySamples()
        {
            const auto colors = formatSamples(GL_TEXTURE_2D_MULTISAMPLE, GL_RGBA8);
            const auto depths = formatSamples(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24);
            std::vector<GLint> result;
            for (const auto count : colors)
            {
                if (count > 1 && std::find(depths.begin(), depths.end(), count) != depths.end())
                {
                    result.push_back(count);
                }
            }
            std::sort(result.begin(), result.end());
            result.erase(std::unique(result.begin(), result.end()), result.end());
            return result;
        }

        static void createSingleColor(GLuint& framebuffer, GLuint& texture, int width, int height)
        {
            glCreateFramebuffers(1, &framebuffer);
            glCreateTextures(GL_TEXTURE_2D, 1, &texture);
            glTextureStorage2D(texture, 1, GL_RGBA8, width, height);
            glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, texture, 0);
            glNamedFramebufferDrawBuffer(framebuffer, GL_COLOR_ATTACHMENT0);
            glNamedFramebufferReadBuffer(framebuffer, GL_COLOR_ATTACHMENT0);
        }

        void resizeTargets()
        {
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            const int divisor = 1 << _resolutionIndex;
            const int targetWidth = std::max(1, width() / divisor);
            const int targetHeight = std::max(1, height() / divisor);
            LearnAntiAliasing::Targets next;
            createSingleColor(next.singleFramebuffer, next.singleColor, targetWidth, targetHeight);
            glCreateRenderbuffers(1, &next.singleDepth);
            glNamedRenderbufferStorage(next.singleDepth, GL_DEPTH_COMPONENT24, targetWidth, targetHeight);
            glNamedFramebufferRenderbuffer(next.singleFramebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, next.singleDepth);
            bool complete = glCheckNamedFramebufferStatus(next.singleFramebuffer, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            if (!_supportedSamples.empty())
            {
                const int samples = _supportedSamples[_sampleIndex];
                glCreateFramebuffers(1, &next.multisampleFramebuffer);
                glCreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &next.multisampleColor);
                glTextureStorage2DMultisample(next.multisampleColor, samples, GL_RGBA8, targetWidth, targetHeight, GL_TRUE);
                glNamedFramebufferTexture(next.multisampleFramebuffer, GL_COLOR_ATTACHMENT0, next.multisampleColor, 0);
                glNamedFramebufferDrawBuffer(next.multisampleFramebuffer, GL_COLOR_ATTACHMENT0);
                glNamedFramebufferReadBuffer(next.multisampleFramebuffer, GL_COLOR_ATTACHMENT0);
                glCreateRenderbuffers(1, &next.multisampleDepth);
                glNamedRenderbufferStorageMultisample(next.multisampleDepth, samples, GL_DEPTH_COMPONENT24, targetWidth, targetHeight);
                glNamedFramebufferRenderbuffer(next.multisampleFramebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, next.multisampleDepth);
                createSingleColor(next.resolveFramebuffer, next.resolvedColor, targetWidth, targetHeight);
                complete = complete
                    && glCheckNamedFramebufferStatus(next.multisampleFramebuffer, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE
                    && glCheckNamedFramebufferStatus(next.resolveFramebuffer, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            }
            if (!complete)
            {
                next.Destroy();
                throw std::runtime_error("Failed to create MSAA comparison framebuffers");
            }
            _targets.Destroy();
            _targets = next;
            _targetWidth = targetWidth;
            _targetHeight = targetHeight;
        }

        void drawObject(const glm::vec3& position, const glm::vec3& scale, const glm::vec3& tint, float angle, bool checker)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::rotate(model, angle, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::rotate(model, 0.22f, glm::vec3(0.0f, 0.0f, 1.0f));
            model = glm::scale(model, scale);
            _sceneProgram.SetUniform("model", model);
            _sceneProgram.SetUniform("tint", tint);
            _sceneProgram.SetUniform("checker", checker);
            Render::OpenGL::Commands::DrawIndexed(
                Render::PrimitiveType::Triangles,
                _indexCount,
                Render::DataType::UInt
            );
        }

        void drawScene()
        {
            glClearColor(0.015f, 0.025f, 0.05f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            drawObject({ 0.0f, 0.0f, 0.0f }, { 1.1f, 1.1f, 1.1f }, { 0.95f, 0.70f, 0.20f }, _angle, _checker);
            drawObject({ -2.0f, 0.0f, -0.5f }, { 0.08f, 2.0f, 0.10f }, { 0.30f, 0.85f, 0.98f }, -0.5f, false);
            drawObject({ 2.0f, 0.0f, -0.5f }, { 0.08f, 2.0f, 0.10f }, { 0.95f, 0.35f, 0.20f }, 0.4f, false);
            drawObject({ 0.0f, -1.6f, -0.3f }, { 2.4f, 0.05f, 0.10f }, { 0.80f, 0.90f, 1.0f }, 0.3f, false);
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
            glm::vec3(3.0f, 2.0f, 7.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -113.0f,
            -14.0f,
            3.0f,
            0.12f
        };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::VertexArray _screenArray;
        Render::OpenGL::ShaderProgram _sceneProgram;
        Render::OpenGL::ShaderProgram _screenProgram;
        LearnAntiAliasing::Targets _targets;
        std::vector<GLint> _supportedSamples;
        uint32_t _indexCount{};
        int _sampleIndex{};
        int _viewMode{};
        int _resolutionIndex{ 2 };
        int _targetWidth{};
        int _targetHeight{};
        float _angle{ 0.4f };
        bool _checker{};
        bool _animate{};
        bool _resizePending{};
    };
}

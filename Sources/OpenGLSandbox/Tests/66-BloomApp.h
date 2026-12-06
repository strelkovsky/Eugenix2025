#pragma once

#include <algorithm>
#include <array>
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
#include "63-HDRToneMappingApp.h"
#include "TestUtils.h"

namespace Eugenix::BloomTutorial66
{
    inline constexpr std::string_view extractFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D hdrImage;
uniform float threshold;
out vec4 color;

vec3 extract(vec3 source)
{
    float luminance = dot(source, vec3(0.2126, 0.7152, 0.0722));
    return source * max(luminance - threshold, 0.0) / max(luminance, 0.00001);
}

void main()
{
    // Sample all four source pixels before averaging so small highlights
    // are not lost when the bloom buffer is reduced to half resolution.
    ivec2 sourceSize = textureSize(hdrImage, 0);
    ivec2 base = ivec2(gl_FragCoord.xy) * 2;
    vec3 sum = vec3(0.0);
    int count = 0;
    for (int y = 0; y < 2; ++y)
    {
        for (int x = 0; x < 2; ++x)
        {
            ivec2 p = base + ivec2(x, y);
            if (all(lessThan(p, sourceSize)))
            {
                sum += extract(max(texelFetch(hdrImage, p, 0).rgb, vec3(0.0)));
                ++count;
            }
        }
    }
    color = vec4(sum / float(max(count, 1)), 1.0);
}
)glsl";

    inline constexpr std::string_view blurFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D sourceImage;
uniform vec2 direction;
out vec4 color;

void main()
{
    // Normalized Gaussian, sigma approximately 2, radius 4.
    const float weights[5] = float[5](0.2041637, 0.1801738, 0.1238315, 0.0662822, 0.0276306);
    vec2 stepUV = direction / vec2(textureSize(sourceImage, 0));
    vec3 sum = texture(sourceImage, uv).rgb * weights[0];
    for (int i = 1; i < 5; ++i)
    {
        vec2 offset = stepUV * float(i);
        sum += (texture(sourceImage, uv + offset).rgb + texture(sourceImage, uv - offset).rgb) * weights[i];
    }
    color = vec4(sum, 1.0);
}
)glsl";

    inline constexpr std::string_view compositeFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D hdrImage;
uniform sampler2D brightImage;
uniform sampler2D bloomImage;
uniform float exposure;
uniform float strength;
uniform float screenWidth;
uniform int enabled;
uniform int splitView;
uniform int displayMode;
out vec4 color;

vec3 linearToSRGB(vec3 value)
{
    vec3 low = value * 12.92;
    vec3 high = 1.055 * pow(max(value, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055;
    return mix(high, low, lessThanEqual(value, vec3(0.0031308)));
}

void main()
{
    vec3 scene = max(texture(hdrImage, uv).rgb, vec3(0.0));
    vec3 bloom = max(texture(bloomImage, uv).rgb, vec3(0.0));
    bool showBloom = enabled != 0 && (splitView == 0 || gl_FragCoord.x >= screenWidth * 0.5);
    vec3 hdr = scene + (showBloom ? bloom * strength : vec3(0.0));
    if (displayMode == 1) hdr = scene;
    if (displayMode == 2) hdr = max(texture(brightImage, uv).rgb, vec3(0.0));
    if (displayMode == 3) hdr = bloom;
    vec3 mapped = vec3(1.0) - exp(-hdr * exposure);
    if (splitView != 0 && displayMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        mapped = vec3(1.0);
    }
    color = vec4(linearToSRGB(mapped), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevBloom66App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _sceneProgram = MakeShaderProgram(HDRTutorial63::sceneVertex, HDRTutorial63::sceneFragment);
            _extractProgram = MakeShaderProgram(HDRTutorial63::screenVertex, BloomTutorial66::extractFragment);
            _blurProgram = MakeShaderProgram(HDRTutorial63::screenVertex, BloomTutorial66::blurFragment);
            _compositeProgram = MakeShaderProgram(HDRTutorial63::screenVertex, BloomTutorial66::compositeFragment);
            createGeometry();
            _screenArray.Create();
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
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            if (_resizePending || !_sceneFramebuffer)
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

            glBindFramebuffer(GL_FRAMEBUFFER, _sceneFramebuffer);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.005f, 0.008f, 0.015f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _sceneProgram.Bind();
            _sceneProgram.SetUniform("viewProjection", viewProjection);
            _sceneProgram.SetUniform("lightIntensity", _lightIntensity);
            _meshArray.Bind();
            drawScene();

            glDisable(GL_DEPTH_TEST);
            OpenGL::Commands::Viewport(0, 0, _bloomWidth, _bloomHeight);
            _screenArray.Bind();
            glBindFramebuffer(GL_FRAMEBUFFER, _brightFramebuffer);
            glBindTextureUnit(0, _hdrColor);
            _extractProgram.Bind();
            _extractProgram.SetUniform("hdrImage", 0);
            _extractProgram.SetUniform("threshold", _threshold);
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);

            GLuint source = _brightColor;
            _blurProgram.Bind();
            _blurProgram.SetUniform("sourceImage", 0);
            for (int i = 0; i < _iterations; ++i)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, _blurFramebuffer[0]);
                glBindTextureUnit(0, source);
                _blurProgram.SetUniform("direction", glm::vec2(1.0f, 0.0f));
                OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);

                glBindFramebuffer(GL_FRAMEBUFFER, _blurFramebuffer[1]);
                glBindTextureUnit(0, _blurColor[0]);
                _blurProgram.SetUniform("direction", glm::vec2(0.0f, 1.0f));
                OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
                source = _blurColor[1];
            }

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            const bool framebufferSRGB = glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;
            glDisable(GL_FRAMEBUFFER_SRGB);
            glBindTextureUnit(0, _hdrColor);
            glBindTextureUnit(1, _brightColor);
            glBindTextureUnit(2, source);
            _compositeProgram.Bind();
            _compositeProgram.SetUniform("hdrImage", 0);
            _compositeProgram.SetUniform("brightImage", 1);
            _compositeProgram.SetUniform("bloomImage", 2);
            _compositeProgram.SetUniform("exposure", _exposure);
            _compositeProgram.SetUniform("strength", _strength);
            _compositeProgram.SetUniform("enabled", _enabled);
            _compositeProgram.SetUniform("splitView", _splitView);
            _compositeProgram.SetUniform("displayMode", _displayMode);
            _compositeProgram.SetUniform("screenWidth", float(width()));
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
            ImGui::SetNextWindowSize(ImVec2(420.0f, 265.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 66: Bloom");
            const char* modes[] = { "Composite", "HDR scene", "Bright pass", "Blurred bloom" };
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Enable bloom", &_enabled);
            ImGui::Checkbox("Split: no bloom | bloom", &_splitView);
            ImGui::SliderFloat("Threshold", &_threshold, 0.0f, 20.0f, "%.2f");
            ImGui::SliderFloat("Bloom strength", &_strength, 0.0f, 3.0f, "%.2f");
            ImGui::SliderInt("Blur pairs", &_iterations, 0, 8);
            ImGui::SliderFloat("Exposure", &_exposure, 0.05f, 3.0f, "%.2f");
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 60.0f, "%.1f");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            destroyTargets();
            _meshArray.Destroy();
            _screenArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _sceneProgram.Destroy();
            _extractProgram.Destroy();
            _blurProgram.Destroy();
            _compositeProgram.Destroy();
        }

    private:
        static void createColorTarget(GLuint& framebuffer, GLuint& texture, int width, int height)
        {
            glCreateFramebuffers(1, &framebuffer);
            glCreateTextures(GL_TEXTURE_2D, 1, &texture);
            glTextureStorage2D(texture, 1, GL_RGBA16F, width, height);
            glTextureParameteri(texture, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(texture, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(framebuffer, GL_COLOR_ATTACHMENT0, texture, 0);
            glNamedFramebufferDrawBuffer(framebuffer, GL_COLOR_ATTACHMENT0);
        }

        void resizeTargets(int width, int height)
        {
            if (width <= 0 || height <= 0)
            {
                return;
            }
            const int bloomWidth = std::max(1, (width + 1) / 2);
            const int bloomHeight = std::max(1, (height + 1) / 2);
            GLuint sceneFramebuffer = 0;
            GLuint hdrColor = 0;
            GLuint depth = 0;
            GLuint brightFramebuffer = 0;
            GLuint brightColor = 0;
            std::array<GLuint, 2> blurFramebuffer{};
            std::array<GLuint, 2> blurColor{};

            createColorTarget(sceneFramebuffer, hdrColor, width, height);
            glCreateRenderbuffers(1, &depth);
            glNamedRenderbufferStorage(depth, GL_DEPTH_COMPONENT24, width, height);
            glNamedFramebufferRenderbuffer(sceneFramebuffer, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
            createColorTarget(brightFramebuffer, brightColor, bloomWidth, bloomHeight);
            for (size_t i = 0; i < blurFramebuffer.size(); ++i)
            {
                createColorTarget(blurFramebuffer[i], blurColor[i], bloomWidth, bloomHeight);
            }
            const bool complete = glCheckNamedFramebufferStatus(sceneFramebuffer, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE
                && glCheckNamedFramebufferStatus(brightFramebuffer, GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE
                && glCheckNamedFramebufferStatus(blurFramebuffer[0], GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE
                && glCheckNamedFramebufferStatus(blurFramebuffer[1], GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
            if (!complete)
            {
                glDeleteFramebuffers(1, &sceneFramebuffer);
                glDeleteTextures(1, &hdrColor);
                glDeleteRenderbuffers(1, &depth);
                glDeleteFramebuffers(1, &brightFramebuffer);
                glDeleteTextures(1, &brightColor);
                glDeleteFramebuffers(2, blurFramebuffer.data());
                glDeleteTextures(2, blurColor.data());
                throw std::runtime_error("Failed to create bloom framebuffers");
            }

            destroyTargets();
            _sceneFramebuffer = sceneFramebuffer;
            _hdrColor = hdrColor;
            _depth = depth;
            _brightFramebuffer = brightFramebuffer;
            _brightColor = brightColor;
            _blurFramebuffer = blurFramebuffer;
            _blurColor = blurColor;
            _bloomWidth = bloomWidth;
            _bloomHeight = bloomHeight;
        }

        void destroyTargets()
        {
            glDeleteFramebuffers(1, &_sceneFramebuffer);
            glDeleteTextures(1, &_hdrColor);
            glDeleteRenderbuffers(1, &_depth);
            glDeleteFramebuffers(1, &_brightFramebuffer);
            glDeleteTextures(1, &_brightColor);
            glDeleteFramebuffers(2, _blurFramebuffer.data());
            glDeleteTextures(2, _blurColor.data());
            _sceneFramebuffer = 0;
            _hdrColor = 0;
            _depth = 0;
            _brightFramebuffer = 0;
            _brightColor = 0;
            _blurFramebuffer = {};
            _blurColor = {};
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
            drawObject({ 0.0f, -1.15f, 0.0f }, { 5.0f, 0.15f, 5.0f }, { 0.35f, 0.35f, 0.35f }, false);
            drawObject({ 0.0f, 1.2f, -4.8f }, { 5.0f, 2.2f, 0.15f }, { 0.32f, 0.32f, 0.32f }, false);
            drawObject({ -4.8f, 1.2f, 0.0f }, { 0.15f, 2.2f, 5.0f }, { 0.32f, 0.32f, 0.32f }, false);
            drawObject({ -1.3f, -0.25f, -1.0f }, { 0.7f, 0.75f, 0.7f }, { 0.60f, 0.26f, 0.10f }, false);
            drawObject({ 1.2f, -0.45f, 0.2f }, { 0.55f, 0.55f, 0.55f }, { 0.12f, 0.32f, 0.65f }, false);
            drawObject({ -2.2f, 1.5f, 1.4f }, { 0.22f, 0.22f, 0.22f }, { 1.0f, 0.35f, 0.18f }, true);
            drawObject({ 2.2f, 1.7f, -1.5f }, { 0.22f, 0.22f, 0.22f }, { 0.18f, 0.40f, 1.0f }, true);
            drawObject({ 0.0f, 3.2f, 0.0f }, { 0.22f, 0.22f, 0.22f }, { 1.0f, 0.90f, 0.68f }, true);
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
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::VertexArray _screenArray;
        Render::OpenGL::ShaderProgram _sceneProgram;
        Render::OpenGL::ShaderProgram _extractProgram;
        Render::OpenGL::ShaderProgram _blurProgram;
        Render::OpenGL::ShaderProgram _compositeProgram;
        GLuint _sceneFramebuffer{};
        GLuint _hdrColor{};
        GLuint _depth{};
        GLuint _brightFramebuffer{};
        GLuint _brightColor{};
        std::array<GLuint, 2> _blurFramebuffer{};
        std::array<GLuint, 2> _blurColor{};
        int _bloomWidth{};
        int _bloomHeight{};
        uint32_t _indexCount{};
        float _exposure{ 0.65f };
        float _lightIntensity{ 18.0f };
        float _threshold{ 2.0f };
        float _strength{ 1.0f };
        int _iterations{ 4 };
        int _displayMode{};
        bool _enabled{ true };
        bool _splitView{};
        bool _resizePending{};
    };
}

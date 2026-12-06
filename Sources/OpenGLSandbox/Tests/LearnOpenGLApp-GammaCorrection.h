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
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"
#include "35-DeferredShadingApp.h"
#include "TestUtils.h"

namespace Eugenix::LearnGammaCorrection
{
    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 texcoord;
uniform mat4 model;
uniform mat4 viewProjection;
out vec3 worldPosition;
out vec3 worldNormal;
out vec2 uv;

void main()
{
    vec4 world = model * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    uv = texcoord;
    gl_Position = viewProjection * world;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
in vec2 uv;
uniform sampler2D srgbAlbedo;
uniform sampler2D rawAlbedo;
uniform float lightIntensity;
uniform float screenWidth;
uniform int attenuationMode;
uniform int viewMode;
uniform int errorMode;
uniform int unlit;
out vec4 color;

vec3 linearToSRGB(vec3 value)
{
    value = max(value, vec3(0.0));
    vec3 low = value * 12.92;
    vec3 high = 1.055 * pow(value, vec3(1.0 / 2.4)) - 0.055;
    return mix(high, low, lessThanEqual(value, vec3(0.0031308)));
}

void main()
{
    if (unlit != 0)
    {
        color = vec4(linearToSRGB(vec3(1.0, 0.72, 0.30)), 1.0);
        return;
    }

    vec3 n = normalize(worldNormal);
    const vec3 lights[4] = vec3[4](
        vec3(-3.0, 0.7, 0.0), vec3(-1.0, 0.7, 0.0),
        vec3(1.0, 0.7, 0.0), vec3(3.0, 0.7, 0.0)
    );
    const float brightness[4] = float[4](0.45, 0.8, 1.2, 1.7);
    float illumination = 0.045;
    for (int i = 0; i < 4; ++i)
    {
        vec3 delta = lights[i] - worldPosition;
        float distanceSquared = max(dot(delta, delta), 0.0001);
        float distance = sqrt(distanceSquared);
        float diffuse = max(dot(n, delta / distance), 0.0);
        float falloff = attenuationMode == 0 ? 1.0 / (1.0 + distanceSquared) : 1.0 / (1.0 + distance);
        illumination += brightness[i] * lightIntensity * diffuse * falloff;
    }

    // Both textures contain identical bytes: the sRGB internal format decodes
    // RGB to linear on sampling; RGBA8 returns the encoded values unchanged.
    vec3 decodedAlbedo = texture(srgbAlbedo, uv * 5.0).rgb;
    vec3 encodedAlbedo = texture(rawAlbedo, uv * 5.0).rgb;
    vec3 correctLinear = clamp(decodedAlbedo * illumination, 0.0, 1.0);
    vec3 encodedLight = clamp(encodedAlbedo * illumination, 0.0, 1.0);
    vec3 correct = linearToSRGB(correctLinear);
    vec3 incorrect;
    if (errorMode == 0) incorrect = encodedLight;
    else if (errorMode == 1) incorrect = linearToSRGB(encodedLight);
    else if (errorMode == 2) incorrect = correctLinear;
    else incorrect = linearToSRGB(correct);

    bool showIncorrect = viewMode == 2 || (viewMode == 0 && gl_FragCoord.x < screenWidth * 0.5);
    vec3 result = showIncorrect ? incorrect : correct;
    if (viewMode == 3)
    {
        result = clamp(abs(correct - incorrect) * 3.0, 0.0, 1.0);
    }
    if (viewMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    // This is already encoded; GL_FRAMEBUFFER_SRGB is disabled during drawing.
    color = vec4(result, 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLGammaCorrectionApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(LearnGammaCorrection::vertexShader, LearnGammaCorrection::fragmentShader);
            createGeometry();
            createTextures();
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
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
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
            const bool framebufferSRGB = glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;
            glDisable(GL_FRAMEBUFFER_SRGB);
            glClearColor(0.025f, 0.035f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _program.Bind();
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("srgbAlbedo", 0);
            _program.SetUniform("rawAlbedo", 1);
            _program.SetUniform("screenWidth", float(width()));
            _program.SetUniform("lightIntensity", _lightIntensity);
            _program.SetUniform("attenuationMode", _attenuationMode);
            _program.SetUniform("viewMode", _viewMode);
            _program.SetUniform("errorMode", _errorMode);
            _srgbTexture.Bind(0);
            _rawTexture.Bind(1);
            _meshArray.Bind();
            drawObject({ 0.0f, -0.05f, 0.0f }, { 6.0f, 0.05f, 6.0f }, false);
            for (float x : { -3.0f, -1.0f, 1.0f, 3.0f })
            {
                drawObject({ x, 0.7f, 0.0f }, { 0.07f, 0.07f, 0.07f }, true);
            }
            if (framebufferSRGB)
            {
                glEnable(GL_FRAMEBUFFER_SRGB);
            }
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(485.0f, 285.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Gamma Correction");
            ImGui::PushItemWidth(220.0f);
            const char* views[] = { "Split: incorrect | correct", "Correct", "Incorrect", "Difference x3" };
            const char* errors[] = { "No decode or output encode", "No texture decode", "No output encoding", "Double output encoding" };
            const char* attenuation[] = { "1 / (1 + distance^2)", "1 / (1 + distance)" };
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            ImGui::Combo("Incorrect pipeline", &_errorMode, errors, IM_ARRAYSIZE(errors));
            ImGui::Combo("Attenuation", &_attenuationMode, attenuation, IM_ARRAYSIZE(attenuation));
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 3.0f, "%.2f");
            ImGui::TextUnformatted("Correct: sRGB decode -> linear light -> sRGB output.");
            ImGui::TextUnformatted("Linear 0.5 encodes to about 0.735 sRGB.");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
        }

        void onCleanup() override
        {
            _meshArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _srgbTexture.Destroy();
            _rawTexture.Destroy();
            _program.Destroy();
        }

    private:
        void createTextures()
        {
            constexpr int size = 256;
            constexpr float pi = 3.14159265358979323846f;
            auto image = Assets::MakeEmptyImage(size, size, 4);
            for (int y = 0; y < size; ++y)
            {
                for (int x = 0; x < size; ++x)
                {
                    const float u = (float(x) + 0.5f) / size;
                    const float v = (float(y) + 0.5f) / size;
                    const float grain = 0.92f + 0.08f * std::sin(2.0f * pi * (v * 14.0f + 0.12f * std::sin(u * 15.0f)));
                    const bool seam = x < 3 || y < 3;
                    const bool dark = ((x / 64) + (y / 64)) % 2 == 0;
                    const float level = (seam ? 0.18f : (dark ? 0.46f : 0.72f)) * grain;
                    const glm::vec3 encoded = glm::vec3(level, level * 0.82f, level * 0.64f);
                    auto* pixel = image.pixels.get() + (y * size + x) * 4;
                    pixel[0] = static_cast<uint8_t>(std::clamp(encoded.r, 0.0f, 1.0f) * 255.0f);
                    pixel[1] = static_cast<uint8_t>(std::clamp(encoded.g, 0.0f, 1.0f) * 255.0f);
                    pixel[2] = static_cast<uint8_t>(std::clamp(encoded.b, 0.0f, 1.0f) * 255.0f);
                    pixel[3] = 255;
                }
            }

            Render::OpenGL::TextureDesc srgbDesc;
            srgbDesc.colorSpace = Render::TextureColorSpace::SRGB;
            _srgbTexture.Create();
            _srgbTexture.Upload(image, srgbDesc);
            Render::OpenGL::TextureDesc rawDesc;
            rawDesc.colorSpace = Render::TextureColorSpace::Linear;
            _rawTexture.Create();
            _rawTexture.Upload(image, rawDesc);
            for (auto* texture : { &_srgbTexture, &_rawTexture })
            {
                glTextureParameteri(texture->NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                glTextureParameteri(texture->NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTextureParameteri(texture->NativeHandle(), GL_TEXTURE_WRAP_S, GL_REPEAT);
                glTextureParameteri(texture->NativeHandle(), GL_TEXTURE_WRAP_T, GL_REPEAT);
            }
        }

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
            _meshArray.Attribute({ 2, 2, DataType::Float, false, offsetof(Vertex, uv) });
        }

        Camera _camera
        {
            glm::vec3(0.0f, 4.5f, 8.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            -28.0f,
            4.0f,
            0.12f
        };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::ShaderProgram _program;
        Render::OpenGL::Texture2D _srgbTexture;
        Render::OpenGL::Texture2D _rawTexture;
        uint32_t _indexCount{};
        float _lightIntensity{ 1.0f };
        int _attenuationMode{};
        int _viewMode{};
        int _errorMode{};
    };
}

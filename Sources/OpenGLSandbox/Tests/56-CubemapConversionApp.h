#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Assets/Image.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/TextureCubemap.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::CubemapConversionTutorial
{
    constexpr float pi = 3.14159265358979323846f;

    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
out vec2 uv;

void main()
{
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D panorama;
uniform samplerCube environment;
uniform mat4 inverseProjection;
uniform mat4 inverseView;
uniform int displayMode;
out vec4 color;

const float pi = 3.14159265358979323846;

void main()
{
    vec4 viewPoint = inverseProjection * vec4(uv * 2.0 - 1.0, 1.0, 1.0);
    vec3 ray = normalize(mat3(inverseView) * (viewPoint.xyz / viewPoint.w));
    vec2 panoramaUV = vec2(atan(ray.z, ray.x) / (2.0 * pi) + 0.5,
                           asin(clamp(ray.y, -1.0, 1.0)) / pi + 0.5);
    vec3 directColor = texture(panorama, panoramaUV).rgb;
    vec3 cubeColor = texture(environment, ray).rgb;

    if (displayMode == 0)
    {
        color = vec4(uv.x < 0.5 ? directColor : cubeColor, 1.0);
        if (abs(uv.x - 0.5) < 0.001)
        {
            color = vec4(1.0);
        }
    }
    else
    {
        color = vec4(displayMode == 1 ? directColor : cubeColor, 1.0);
    }
}
)glsl";

    // Texture rows use OpenGL's bottom-to-top convention, with x pointing right.
    inline glm::vec3 FaceDirection(int face, float s, float t)
    {
        switch (face)
        {
        case 0: return glm::normalize(glm::vec3( 1.0f, -t, -s));
        case 1: return glm::normalize(glm::vec3(-1.0f, -t,  s));
        case 2: return glm::normalize(glm::vec3( s,  1.0f,  t));
        case 3: return glm::normalize(glm::vec3( s, -1.0f, -t));
        case 4: return glm::normalize(glm::vec3( s, -t,  1.0f));
        default: return glm::normalize(glm::vec3(-s, -t, -1.0f));
        }
    }

    inline glm::vec3 SamplePanorama(const Assets::ImageData& image, const glm::vec3& direction)
    {
        const float u = std::atan2(direction.z, direction.x) / (2.0f * pi) + 0.5f;
        const float v = std::asin(std::clamp(direction.y, -1.0f, 1.0f)) / pi + 0.5f;
        const float x = u * image.width - 0.5f;
        const float y = v * image.height - 0.5f;
        const int x0 = static_cast<int>(std::floor(x));
        const int y0 = static_cast<int>(std::floor(y));
        const float fx = x - std::floor(x);
        const float fy = y - std::floor(y);

        const auto texel = [&](int px, int py)
        {
            px = (px % image.width + image.width) % image.width;
            py = std::clamp(py, 0, image.height - 1);
            const auto* pixel = image.pixels.get() + (py * image.width + px) * 4;
            return glm::vec3(pixel[0], pixel[1], pixel[2]) / 255.0f;
        };

        const auto bottom = glm::mix(texel(x0, y0), texel(x0 + 1, y0), fx);
        const auto top = glm::mix(texel(x0, y0 + 1), texel(x0 + 1, y0 + 1), fx);
        return glm::mix(bottom, top, fy);
    }
}

namespace Eugenix
{
    class OGLDevCubemap56App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _wasSeamless = glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS) == GL_TRUE;
            _program = MakeShaderProgram(
                CubemapConversionTutorial::vertexShader,
                CubemapConversionTutorial::fragmentShader
            );
            _vertexArray.Create();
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

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            const auto projection = glm::perspective(
                glm::radians(65.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            );
            _program.Bind();
            _program.SetUniform("inverseProjection", glm::inverse(projection));
            _program.SetUniform("inverseView", glm::inverse(_camera.CalculateViewMatrix()));
            _program.SetUniform("panorama", 0);
            _program.SetUniform("environment", 1);
            _program.SetUniform("displayMode", _displayMode);
            _panorama.Bind(0);
            _cubemap.Bind(1);
            _vertexArray.Bind();
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390.0f, 130.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 56: Cubemap conversion");
            const char* modes[] = { "Split comparison", "Panorama", "Cubemap" };
            ImGui::SetNextItemWidth(160.0f);
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::TextUnformatted("Left: panorama. Right: generated cubemap.");
            ImGui::TextUnformatted("Hold RMB to look around; WASD / Q,E: move.");
            ImGui::TextUnformatted("The background responds to rotation only.");
            ImGui::End();
        }

        void onCleanup() override
        {
            if (!_wasSeamless)
            {
                glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
            }
            _vertexArray.Destroy();
            _panorama.Destroy();
            _cubemap.Destroy();
            _program.Destroy();
        }

    private:
        void createTextures()
        {
            using namespace CubemapConversionTutorial;
            using namespace Render;

            constexpr int panoramaWidth = 1024;
            constexpr int panoramaHeight = 512;
            constexpr int faceSize = 256;
            auto image = Assets::MakeEmptyImage(panoramaWidth, panoramaHeight, 4);

            // A periodic procedural panorama makes orientation and seams visible without external assets.
            for (int y = 0; y < panoramaHeight; ++y)
            {
                const float v = (float(y) + 0.5f) / panoramaHeight;
                const float latitude = (v - 0.5f) * pi;
                for (int x = 0; x < panoramaWidth; ++x)
                {
                    const float u = (float(x) + 0.5f) / panoramaWidth;
                    const float longitude = (u - 0.5f) * 2.0f * pi;
                    const float horizon = 0.48f + 0.035f * std::sin(longitude * 5.0f) +
                        0.018f * std::sin(longitude * 11.0f + 0.4f);
                    const float height = std::clamp((v - horizon) * 4.0f, 0.0f, 1.0f);
                    glm::vec3 color = v < horizon
                        ? glm::vec3(0.15f, 0.27f, 0.18f)
                        : glm::mix(glm::vec3(0.85f, 0.71f, 0.51f), glm::vec3(0.15f, 0.39f, 0.70f), height);
                    const glm::vec3 dir(std::cos(latitude) * std::cos(longitude), std::sin(latitude),
                                        std::cos(latitude) * std::sin(longitude));
                    const float sun = std::pow(std::max(glm::dot(dir, glm::normalize(glm::vec3(0.5f, 0.42f, -0.75f))), 0.0f), 400.0f);
                    color = glm::mix(color, glm::vec3(1.0f, 0.96f, 0.78f), sun);
                    const float marker = std::pow(std::max(std::cos(longitude * 6.0f), 0.0f), 60.0f);
                    if (v > horizon && v < horizon + 0.12f)
                    {
                        color = glm::mix(color, glm::vec3(0.92f, 0.20f, 0.12f), marker * 0.8f);
                    }
                    auto* pixel = image.pixels.get() + (y * panoramaWidth + x) * 4;
                    pixel[0] = static_cast<uint8_t>(std::clamp(color.r, 0.0f, 1.0f) * 255.0f);
                    pixel[1] = static_cast<uint8_t>(std::clamp(color.g, 0.0f, 1.0f) * 255.0f);
                    pixel[2] = static_cast<uint8_t>(std::clamp(color.b, 0.0f, 1.0f) * 255.0f);
                    pixel[3] = 255;
                }
            }

            std::array<Assets::ImageData, 6> faces;
            for (int face = 0; face < 6; ++face)
            {
                faces[face] = Assets::MakeEmptyImage(faceSize, faceSize, 4);
                for (int y = 0; y < faceSize; ++y)
                {
                    const float t = 2.0f * (float(y) + 0.5f) / faceSize - 1.0f;
                    for (int x = 0; x < faceSize; ++x)
                    {
                        const float s = 2.0f * (float(x) + 0.5f) / faceSize - 1.0f;
                        const auto color = SamplePanorama(image, FaceDirection(face, s, t));
                        auto* pixel = faces[face].pixels.get() + (y * faceSize + x) * 4;
                        pixel[0] = static_cast<uint8_t>(std::clamp(color.r, 0.0f, 1.0f) * 255.0f);
                        pixel[1] = static_cast<uint8_t>(std::clamp(color.g, 0.0f, 1.0f) * 255.0f);
                        pixel[2] = static_cast<uint8_t>(std::clamp(color.b, 0.0f, 1.0f) * 255.0f);
                        pixel[3] = 255;
                    }
                }
            }

            _panorama.Create();
            _panorama.Upload(
                image,
                { .colorSpace = TextureColorSpace::Linear, .mipLevels = 1, .generateMipmaps = false }
            );
            glTextureParameteri(_panorama.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_panorama.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_panorama.NativeHandle(), GL_TEXTURE_WRAP_S, GL_REPEAT);
            glTextureParameteri(_panorama.NativeHandle(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

            _cubemap.Create();
            _cubemap.Storage(faces);
            _cubemap.Update(faces);
            glTextureParameteri(_cubemap.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_cubemap.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTextureParameteri(_cubemap.NativeHandle(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_cubemap.NativeHandle(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_cubemap.NativeHandle(), GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
            glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
        }

        Camera _camera
        {
            glm::vec3(0.0f, 0.0f, 0.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            0.0f,
            3.0f,
            0.12f
        };
        Render::OpenGL::VertexArray _vertexArray;
        Render::OpenGL::ShaderProgram _program;
        Render::OpenGL::Texture2D _panorama;
        Render::OpenGL::TextureCubemap _cubemap;
        int _displayMode{};
        bool _wasSeamless{};
    };
}

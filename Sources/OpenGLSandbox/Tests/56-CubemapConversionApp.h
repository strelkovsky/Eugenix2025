#pragma once

#include <cmath>
#include <cstdint>
#include <string_view>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "SandboxCommon/Imaging/Environment.h"
#include "TextureUpload.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/TextureCubemap.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::CubemapConversionTutorial
{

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
            const auto panorama = Sandbox::Environment::SkyPanorama();
            Tutorial::UploadTexture(_panorama, panorama, {.wrapT = GL_CLAMP_TO_EDGE});
            Tutorial::UploadCubemap(_cubemap, Sandbox::Environment::SkyCube(panorama));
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

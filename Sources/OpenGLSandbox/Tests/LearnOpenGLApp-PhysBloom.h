#pragma once

#include "TutorialSupport/HdrSceneShaders.h"
#include "TutorialSupport/FullscreenTriangle.h"
#include "TutorialSupport/HdrRoom.h"
#include "TutorialSupport/HdrTarget.h"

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
#include "TestUtils.h"

namespace Eugenix::LearnPhysBloom
{
    inline constexpr std::string_view extractFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D sourceImage;
out vec4 color;
void main()
{
    vec2 d = 0.5 / vec2(textureSize(sourceImage, 0));
    vec3 sum = texture(sourceImage, uv + vec2(-d.x, -d.y)).rgb;
    sum += texture(sourceImage, uv + vec2(d.x, -d.y)).rgb;
    sum += texture(sourceImage, uv + vec2(-d.x, d.y)).rgb;
    sum += texture(sourceImage, uv + vec2(d.x, d.y)).rgb;
    color = vec4(sum * 0.25, 1.0);
}
)glsl";

    inline constexpr std::string_view blurFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D sourceImage;
uniform float filterRadius;
out vec4 color;
void main()
{
    vec2 d = vec2(filterRadius) / vec2(textureSize(sourceImage, 0));
    vec3 sum = texture(sourceImage, uv).rgb * 4.0;
    sum += (texture(sourceImage, uv + vec2(d.x, 0)).rgb + texture(sourceImage, uv - vec2(d.x, 0)).rgb) * 2.0;
    sum += (texture(sourceImage, uv + vec2(0, d.y)).rgb + texture(sourceImage, uv - vec2(0, d.y)).rgb) * 2.0;
    sum += texture(sourceImage, uv + vec2(d.x, d.y)).rgb + texture(sourceImage, uv - vec2(d.x, d.y)).rgb;
    sum += texture(sourceImage, uv + vec2(d.x, -d.y)).rgb + texture(sourceImage, uv + vec2(-d.x, d.y)).rgb;
    color = vec4(sum / 16.0, 1.0);
}
)glsl";

    inline constexpr std::string_view compositeFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D hdrImage;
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
    return mix(1.055 * pow(max(value, vec3(0)), vec3(1.0 / 2.4)) - 0.055,
               value * 12.92, lessThanEqual(value, vec3(0.0031308)));
}
void main()
{
    vec3 scene = max(texture(hdrImage, uv).rgb, vec3(0));
    vec3 bloom = max(texture(bloomImage, uv).rgb / 5.0, vec3(0));
    bool showBloom = enabled != 0 && (splitView == 0 || gl_FragCoord.x >= screenWidth * 0.5);
    vec3 hdr = showBloom ? mix(scene, bloom, strength) : scene;
    if (displayMode == 1) hdr = scene;
    if (displayMode == 2) hdr = bloom;
    vec3 mapped = vec3(1.0) - exp(-hdr * exposure);
    if (splitView != 0 && displayMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) mapped = vec3(1);
    color = vec4(linearToSRGB(mapped), 1.0);
}
)glsl";

}

namespace Eugenix
{
    class LearnOpenGLPhysBloomApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _sceneProgram = MakeShaderProgram(Tutorial::HdrSceneShaders::sceneVertex, Tutorial::HdrSceneShaders::sceneFragment);
            _extractProgram = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, LearnPhysBloom::extractFragment);
            _blurProgram = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, LearnPhysBloom::blurFragment);
            _compositeProgram = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, LearnPhysBloom::compositeFragment);
            createScene();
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
            if (_resizePending || !_sceneTarget.Texture())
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

            _sceneTarget.Bind();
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
            Tutorial::DrawHdrRoom(_scene, _sceneProgram);

            glDisable(GL_DEPTH_TEST);
            _extractProgram.Bind();
            _extractProgram.SetUniform("sourceImage", 0);
            GLuint source = _sceneTarget.Texture();
            for (size_t i = 0; i < _mipTargets.size(); ++i)
            {
                _mipTargets[i].Bind();
                OpenGL::Commands::Viewport(0, 0, _mipTargets[i].Width(), _mipTargets[i].Height());
                glBindTextureUnit(0, source);
                Tutorial::DrawFullscreenTriangle(_screenArray.NativeHandle());
                source = _mipTargets[i].Texture();
            }
            glEnable(GL_BLEND);
            glBlendEquation(GL_FUNC_ADD);
            glBlendFunc(GL_ONE, GL_ONE);
            _blurProgram.Bind();
            _blurProgram.SetUniform("sourceImage", 0);
            _blurProgram.SetUniform("filterRadius", _filterRadius);
            for (int i = int(_mipTargets.size()) - 2; i >= 0; --i)
            {
                _mipTargets[i].Bind();
                OpenGL::Commands::Viewport(0, 0, _mipTargets[i].Width(), _mipTargets[i].Height());
                glBindTextureUnit(0, _mipTargets[i + 1].Texture());
                Tutorial::DrawFullscreenTriangle(_screenArray.NativeHandle());
            }
            glDisable(GL_BLEND);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            const bool framebufferSRGB = glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;
            glDisable(GL_FRAMEBUFFER_SRGB);
            glBindTextureUnit(0, _sceneTarget.Texture());
            glBindTextureUnit(1, _mipTargets[0].Texture());
            _compositeProgram.Bind();
            _compositeProgram.SetUniform("hdrImage", 0);
            _compositeProgram.SetUniform("bloomImage", 1);
            _compositeProgram.SetUniform("exposure", _exposure);
            _compositeProgram.SetUniform("strength", _strength);
            _compositeProgram.SetUniform("enabled", _enabled);
            _compositeProgram.SetUniform("splitView", _splitView);
            _compositeProgram.SetUniform("displayMode", _displayMode);
            _compositeProgram.SetUniform("screenWidth", float(width()));
            Tutorial::DrawFullscreenTriangle(_screenArray.NativeHandle());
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
            ImGui::Begin("LearnOpenGL: Physically Based Bloom");
            const char* modes[] = { "Composite", "HDR scene", "Bloom pyramid" };
            ImGui::Combo("Display", &_displayMode, modes, IM_ARRAYSIZE(modes));
            ImGui::Checkbox("Enable bloom", &_enabled);
            ImGui::Checkbox("Split: no bloom | bloom", &_splitView);
            ImGui::SliderFloat("Bloom strength", &_strength, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Filter radius", &_filterRadius, 0.25f, 3.0f, "%.2f");
            ImGui::SliderFloat("Exposure", &_exposure, 0.05f, 3.0f, "%.2f");
            ImGui::SliderFloat("Light intensity", &_lightIntensity, 0.0f, 60.0f, "%.1f");
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
        }

        void onCleanup() override
        {
            _sceneTarget = {};
            _mipTargets = {};
            _mesh.Destroy();
            _screenArray.Destroy();
            _sceneProgram.Destroy();
            _extractProgram.Destroy();
            _blurProgram.Destroy();
            _compositeProgram.Destroy();
        }

    private:
        void resizeTargets(int width, int height)
        {
            if (width <= 0 || height <= 0)
            {
                return;
            }

            using Tutorial::HdrTarget;
            auto scene = HdrTarget::Create(width, height, GL_LINEAR, HdrTarget::Depth::Depth24);
            decltype(_mipTargets) mips;
            for (auto& mip : mips)
            {
                width = (width + 1) / 2;
                height = (height + 1) / 2;
                mip = HdrTarget::Create(width, height, GL_LINEAR);
            }

            _sceneTarget = std::move(scene);
            _mipTargets = std::move(mips);
        }

        void createScene()
        {
            _mesh.Create(Tutorial::MakeCube(), Tutorial::PositionNormalUV);
            _scene = Tutorial::MakeHdrRoom(_mesh, {
                .floorAlbedo = 0.35f,
                .wallAlbedo = 0.32f,
                .lampHalfExtent = 0.22f
            });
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
        Tutorial::Mesh _mesh;
        Tutorial::Scene _scene;
        Render::OpenGL::VertexArray _screenArray;
        Render::OpenGL::ShaderProgram _sceneProgram;
        Render::OpenGL::ShaderProgram _extractProgram;
        Render::OpenGL::ShaderProgram _blurProgram;
        Render::OpenGL::ShaderProgram _compositeProgram;
        Tutorial::HdrTarget _sceneTarget;
        std::array<Tutorial::HdrTarget, 5> _mipTargets;
        float _exposure{ 0.65f };
        float _lightIntensity{ 18.0f };
        float _filterRadius{ 1.0f };
        float _strength{ 0.18f };
        int _displayMode{};
        bool _enabled{ true };
        bool _splitView{};
        bool _resizePending{};
    };
}

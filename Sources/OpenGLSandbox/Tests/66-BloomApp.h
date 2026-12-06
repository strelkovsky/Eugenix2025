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
            _sceneProgram = MakeShaderProgram(Tutorial::HdrSceneShaders::sceneVertex, Tutorial::HdrSceneShaders::sceneFragment);
            _extractProgram = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, BloomTutorial66::extractFragment);
            _blurProgram = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, BloomTutorial66::blurFragment);
            _compositeProgram = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, BloomTutorial66::compositeFragment);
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
            OpenGL::Commands::Viewport(0, 0, _brightTarget.Width(), _brightTarget.Height());
            _brightTarget.Bind();
            glBindTextureUnit(0, _sceneTarget.Texture());
            _extractProgram.Bind();
            _extractProgram.SetUniform("hdrImage", 0);
            _extractProgram.SetUniform("threshold", _threshold);
            Tutorial::DrawFullscreenTriangle(_screenArray.NativeHandle());

            GLuint source = _brightTarget.Texture();
            _blurProgram.Bind();
            _blurProgram.SetUniform("sourceImage", 0);
            for (int i = 0; i < _iterations; ++i)
            {
                _blurTargets[0].Bind();
                glBindTextureUnit(0, source);
                _blurProgram.SetUniform("direction", glm::vec2(1.0f, 0.0f));
                Tutorial::DrawFullscreenTriangle(_screenArray.NativeHandle());

                _blurTargets[1].Bind();
                glBindTextureUnit(0, _blurTargets[0].Texture());
                _blurProgram.SetUniform("direction", glm::vec2(0.0f, 1.0f));
                Tutorial::DrawFullscreenTriangle(_screenArray.NativeHandle());
                source = _blurTargets[1].Texture();
            }

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            const bool framebufferSRGB = glIsEnabled(GL_FRAMEBUFFER_SRGB) == GL_TRUE;
            glDisable(GL_FRAMEBUFFER_SRGB);
            glBindTextureUnit(0, _sceneTarget.Texture());
            glBindTextureUnit(1, _brightTarget.Texture());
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
            _sceneTarget = {};
            _brightTarget = {};
            _blurTargets = {};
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
            const int bloomWidth = (width + 1) / 2;
            const int bloomHeight = (height + 1) / 2;
            auto bright = HdrTarget::Create(bloomWidth, bloomHeight, GL_LINEAR);
            std::array<HdrTarget, 2> blur;
            for (auto& target : blur)
            {
                target = HdrTarget::Create(bloomWidth, bloomHeight, GL_LINEAR);
            }

            _sceneTarget = std::move(scene);
            _brightTarget = std::move(bright);
            _blurTargets = std::move(blur);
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
        Tutorial::HdrTarget _brightTarget;
        std::array<Tutorial::HdrTarget, 2> _blurTargets;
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

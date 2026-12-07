#pragma once

#include "TutorialSupport/ProceduralTextures.h"
#include "TutorialSupport/DeferredLighting.h"
#include "TutorialSupport/DeferredShaders.h"
#include "TutorialSupport/FullscreenTriangle.h"
#include "TutorialSupport/DeferredScene.h"

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Render/OpenGL/GBuffer.h"
#include "Render/OpenGL/Texture2D.h"
#include "TestUtils.h"

namespace Eugenix
{
    class OGLDevDeferred36App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _geometryProgram = MakeShaderProgram(Tutorial::DeferredShaders::geometryVertex, Tutorial::DeferredShaders::geometryFragment);
            _directionalProgram = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, Tutorial::DeferredShaders::directionalFragment);
            _pointProgram = MakeShaderProgram(Tutorial::DeferredShaders::lightVertex, Tutorial::DeferredShaders::pointFragment);
            _pointProgram.SetUniform("attenuationCoefficients", Tutorial::DeferredPointAttenuation);
            createGeometry();
            Tutorial::CreateDeferredCheckerTexture(_checkerTexture);
            createSphere();
            _screenVao.Create(); _gBuffer.Resize(width(), height());
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }
        void onUpdate(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animate) _time += dt;
        }
        void onResize() override { _resizePending = true; }
        void onRender() override
        {
            using namespace Render;
            if (_resizePending) { _gBuffer.Resize(width(), height()); _resizePending = false; }
            const auto viewProjection = glm::perspective(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) * _camera.CalculateViewMatrix();
            _gBuffer.BindForGeometry();
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
            glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _geometryProgram.Bind(); _geometryProgram.SetUniform("viewProjection", viewProjection);
            _geometryProgram.SetUniform("albedoTexture", 0); _checkerTexture.Bind(0);
            const float angle = _time * 0.35f;
            Tutorial::DrawDeferredScene(_mesh, _geometryProgram, angle, -angle);

            glBindFramebuffer(GL_FRAMEBUFFER, 0); glDepthMask(GL_FALSE); glDisable(GL_DEPTH_TEST);
            glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
            for (int i = 0; i < 3; ++i) glBindTextureUnit(i, _gBuffer.Texture(static_cast<OpenGL::GBuffer::Channel>(i)));
            glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE);
            const glm::vec2 screenSize(width(), height());
            const auto eyePosition = _camera.getCameraPosition();
            if (_directional)
            {
                _directionalProgram.Bind();
                Tutorial::SetDeferredViewUniforms(_directionalProgram, screenSize, eyePosition);
                Tutorial::DrawFullscreenTriangle(_screenVao.NativeHandle());
            }
            if (_points)
            {
                _pointProgram.Bind();
                Tutorial::SetDeferredViewUniforms(_pointProgram, screenSize, eyePosition);
                _sphere.Bind();
                glEnable(GL_CULL_FACE); glCullFace(GL_BACK); glFrontFace(GL_CCW);
                for (const auto& light : Tutorial::MakeDeferredPointLights(_time))
                {
                    _pointProgram.SetUniform("transform", viewProjection * light.VolumeModel());
                    Tutorial::SetDeferredPointLightUniforms(_pointProgram, light);
                    _sphere.DrawBound();
                }
            }
            glDisable(GL_CULL_FACE); glDisable(GL_BLEND); glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
        }
        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 36: deferred lighting");
            ImGui::Checkbox("Directional light", &_directional);
            ImGui::Checkbox("Point lights", &_points);
            ImGui::Checkbox("Animate", &_animate);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::TextUnformatted("Light volumes demonstrate tutorial 36 limitations.");
            ImGui::End();
        }
        void onCleanup() override
        {
            _gBuffer.Destroy(); _mesh.Destroy(); _screenVao.Destroy(); _sphere.Destroy();
            _checkerTexture.Destroy(); _geometryProgram.Destroy(); _directionalProgram.Destroy(); _pointProgram.Destroy();
        }
    private:
        void createSphere()
        {
            _sphere.Create(Tutorial::MakeSphere(24, 32), Tutorial::PositionNormalUV);
        }
        void createGeometry()
        {
            _mesh.Create(Tutorial::MakeCube(), Tutorial::PositionNormalUV);
        }

        Camera _camera{glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f};
        Render::OpenGL::GBuffer _gBuffer;
        Tutorial::Mesh _mesh, _sphere;
        Render::OpenGL::VertexArray _screenVao;
        Render::OpenGL::Texture2D _checkerTexture;
        Render::OpenGL::ShaderProgram _geometryProgram, _directionalProgram, _pointProgram;
        float _time{0.35f};
        bool _animate{true}, _directional{true}, _points{true}, _resizePending{};
    };
}


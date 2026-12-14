#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Camera/InertialCamera.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevGLMCamera55App final : public RasterLesson
    {
      public:
        OGLDevGLMCamera55App(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) GridProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) float gridRadius{};
            alignas(16) float cellSize{};
            alignas(16) float minPixels{};
            alignas(16) int showAxes{};
        };
        Pass<GridProgramParams> _gridProgram{{"GLMCamera_gridProgram.vert", "GLMCamera_gridProgram.frag"}};
        struct alignas(16) ObjectProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::mat4 model{};
            alignas(16) glm::vec3 objectColor{};
        };
        Pass<ObjectProgramParams> _objectProgram{
            {"GLMCamera_objectProgram.vert", "GLMCamera_objectProgram.frag"}};

      protected:
        Result<> prepareSample() override
        {
            _camera.Reset();
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.Update(getKeys(), getMouseButtons(), getXChange(), getYChange(), deltaTime);
        }

        Result<> drawSample() override
        {

            clearColor(0.075f, 0.09f, 0.12f, 1.0f);
            start();

            const auto projection =
                perspectiveNO(glm::radians(_fieldOfView), float(width()) / float(height()), 0.1f, 300.0f);
            const auto viewProjection = projection * _camera.Pose().View();

            select(_vertexArray);
            use(_objectProgram);
            _objectProgram.params.viewProjection = viewProjection;
            EX_TRY(drawObject(glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.90f, 0.50f, 0.22f)));
            EX_TRY(drawObject(glm::vec3(2.0f, 0.5f, -2.0f), glm::vec3(0.25f, 0.65f, 0.85f)));
            EX_TRY(drawObject(glm::vec3(-2.0f, 0.5f, -3.0f), glm::vec3(0.48f, 0.75f, 0.34f)));

            _gridProgram.program.blend = Blend::Alpha;
            _gridProgram.program.depthWrite = false;
            use(_gridProgram);
            _gridProgram.params.viewProjection = viewProjection;
            _gridProgram.params.cameraPosition = _camera.Pose().Position();
            _gridProgram.params.gridRadius = 80.0f;
            _gridProgram.params.cellSize = 0.5f;
            _gridProgram.params.minPixels = 5.0f;
            _gridProgram.params.showAxes = true;

            EX_TRY(vertices(6));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(420.0f, 335.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 55: GLM Camera");

            const auto& pose = _camera.Pose();
            const auto position = pose.Position();
            const auto forward = pose.Forward();
            const auto right = pose.Right();
            const auto up = pose.Up();
            ImGui::Text("Position: %.2f  %.2f  %.2f", position.x, position.y, position.z);
            ImGui::Text("Forward:  %.2f  %.2f  %.2f", forward.x, forward.y, forward.z);
            ImGui::Text("Right:    %.2f  %.2f  %.2f", right.x, right.y, right.z);
            ImGui::Text("Up:       %.2f  %.2f  %.2f", up.x, up.y, up.z);
            ImGui::Text("Yaw: %.1f  Pitch: %.1f  Speed: %.2f", _camera.Yaw(), pose.Pitch(),
                        glm::length(_camera.Velocity()));
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Acceleration", &_camera.acceleration, 1.0f, 50.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Damping", &_camera.damping, 1.0f, 12.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Max speed", &_camera.maxSpeed, 1.0f, 12.0f);
            ImGui::SetNextItemWidth(160.0f);
            ImGui::SliderFloat("Field of view", &_fieldOfView, 30.0f, 90.0f);
            if (ImGui::Button("Reset camera"))
            {
                _camera.Reset();
            }
            ImGui::TextUnformatted("WASD / Q,E: move; Shift: boost; RMB: look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> drawObject(const glm::vec3& position, const glm::vec3& color)
        {
            _objectProgram.params.model = glm::translate(glm::mat4(1.0f), position);
            _objectProgram.params.objectColor = color;
            EX_TRY(vertices(36));
            return {};
        }

        Sandbox::InertialCamera _camera;
        Mesh _vertexArray;

        float _fieldOfView{45.0f};
    };
} // namespace Eugenix::Vulkan::Tutorial

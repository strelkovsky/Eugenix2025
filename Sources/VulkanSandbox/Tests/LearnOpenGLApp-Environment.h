#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/Imaging/Environment.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLEnvironmentApp final : public RasterLesson
    {
      public:
        LearnOpenGLEnvironmentApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) BackgroundParams
        {
            alignas(16) glm::mat4 inverseProjection{};
            alignas(16) glm::mat4 inverseView{};
        };
        Pass<BackgroundParams> _background{{"Environment_background.vert", "Environment_background.frag"}};
        struct alignas(16) ObjectParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) int mode{};
            alignas(16) float ior{};
        };
        Pass<ObjectParams> _object{{"Environment_object.vert", "Environment_object.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Geometry::CreateSphere(48, 32, 1.35f), Geometry::VertexFormat::PositionNormal,
                                  _vao, _count));
            EX_ASSIGN(_environment, pixels(Sandbox::Environment::ColorCube(), VK_FORMAT_R8G8B8A8_UNORM));
            return {};
        }
        void update(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }
        Result<> drawSample() override
        {

            const auto view = _camera.CalculateViewMatrix();
            const auto proj =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);

            clearColor(0, 0, 0, 1);
            start();
            _background.inputs.textures[0] = _object.inputs.textures[0] = _environment;
            _background.program.useDepth = false;
            use(_background);
            _background.params.inverseView = glm::inverse(view);
            _background.params.inverseProjection = glm::inverse(proj);
            select(_screenVao);
            EX_TRY(vertices(3));
            use(_object);
            _object.params.viewProjection = proj * view;
            _object.params.cameraPosition = _camera.getCameraPosition();
            _object.params.mode = _mode;
            _object.params.ior = _ior;
            select(_vao);
            EX_TRY(indexed(_count));

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(340, 150), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: environment mapping");
            const char* modes[] = {"Reflection", "Refraction"};
            ImGui::Combo("Mode", &_mode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Refractive index", &_ior, 1.0f, 2.5f, "%.2f");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::End();
            return {};
        }

      private:
        Camera _camera{glm::vec3(0, 0, 6), glm::vec3(0, 1, 0), -90, 0, 3.0f, 0.12f};
        Texture* _environment{};
        Mesh _vao, _screenVao;

        uint32_t _count{};
        int _mode{};
        float _ior{1.52f};
    };
} // namespace Eugenix::Vulkan::Tutorial

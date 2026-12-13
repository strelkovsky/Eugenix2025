#pragma once
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    namespace LearnAdvancedGLSLData
    {
        struct CameraMatrices
        {
            glm::mat4 projection, view;
        };
    } // namespace LearnAdvancedGLSLData
    class LearnOpenGLAdvancedGLSLApp final : public RasterLesson
    {
      public:
        LearnOpenGLAdvancedGLSLApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        struct alignas(16) ProgramAParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) int viewMode{};
            alignas(16) glm::vec2 viewportSize{};
        };
        Pass<ProgramAParams> _programA{{"AdvancedGLSL_programA.vert", "AdvancedGLSL_programA.frag"}};
        struct alignas(16) ProgramBParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) int viewMode{};
            alignas(16) glm::vec2 viewportSize{};
        };
        Pass<ProgramBParams> _programB{{"AdvancedGLSL_programB.vert", "AdvancedGLSL_programB.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(createGeometry());
            EX_TRY(createCameraBuffer());
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());

            if (_animate)
            {
                _angle += deltaTime * 0.7f;
            }
        }

        Result<> drawSample() override
        {

            clearColor(0.04f, 0.06f, 0.09f, 1.0f);
            start();

            LearnAdvancedGLSLData::CameraMatrices matrices;
            matrices.projection =
                perspectiveNO(glm::radians(_fieldOfView), float(width()) / float(height()), 0.1f, 100.0f);
            matrices.view = _camera.CalculateViewMatrix();

            EX_TRY(_cameraBuffer->write(&matrices, sizeof(matrices)));
            bindings.camera = _cameraBuffer;

            select(_vertexArray);
            EX_TRY(drawPanel(_programA, glm::vec3(-1.25f, 1.05f, 0.0f), false));
            EX_TRY(drawPanel(_programB, glm::vec3(1.25f, 1.05f, 0.0f), true));
            EX_TRY(drawPanel(_programB, glm::vec3(-1.25f, -1.05f, 0.0f), true));
            EX_TRY(drawPanel(_programA, glm::vec3(1.25f, -1.05f, 0.0f), false));

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390.0f, 205.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Advanced GLSL");

            const char* modes[] = {"Program colors", "Front / back faces", "Fragment coordinates",
                                   "Fragment depth", "Vertex ID colors"};

            ImGui::Combo("View", &_viewMode, modes, IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Field of view", &_fieldOfView, 30.0f, 75.0f);
            ImGui::Checkbox("Animate rotation", &_animate);
            ImGui::TextUnformatted("Front = green; back = red.");
            ImGui::TextUnformatted("Both programs use the same camera UBO.");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look.");
            ImGui::End();
            return {};
        }

      private:
        Result<> createGeometry()
        {

            const std::array<glm::vec3, 6> vertices = {{{-0.75f, -0.65f, 0.0f},
                                                        {0.75f, -0.65f, 0.0f},
                                                        {0.75f, 0.65f, 0.0f},
                                                        {-0.75f, -0.65f, 0.0f},
                                                        {0.75f, 0.65f, 0.0f},
                                                        {-0.75f, 0.65f, 0.0f}}};

            EX_ASSIGN(_vertexBuffer, storage(sizeof(vertices), vertices.data()));

            EX_TRY(_vertexArray.vertices(0, _vertexBuffer, sizeof(glm::vec3)));
            _vertexArray.attribute(0, 3, 0);
            return {};
        }

        Result<> createCameraBuffer()
        {

            EX_ASSIGN(_cameraBuffer, storage(sizeof(LearnAdvancedGLSLData::CameraMatrices), nullptr));
            return {};
        }

        Result<> drawPanel(auto& program, const glm::vec3& position, bool backFace)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            const float rotation = _angle + (backFace ? glm::pi<float>() : 0.0f);
            model = glm::rotate(model, rotation, glm::vec3(0.0f, 1.0f, 0.0f));

            use(program);
            program.params.model = model;
            program.params.viewMode = _viewMode;
            program.params.viewportSize = glm::vec2(float(width()), float(height()));

            EX_TRY(vertices(6));
            return {};
        }

        Camera _camera{glm::vec3(0.0f, 0.0f, 7.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 3.0f, 0.12f};
        Buffer* _vertexBuffer{};
        Buffer* _cameraBuffer{};
        Mesh _vertexArray;

        float _fieldOfView{45.0f};
        float _angle{};
        int _viewMode{};
        bool _animate{};
    };
} // namespace Eugenix::Vulkan::Tutorial

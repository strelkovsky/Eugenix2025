#pragma once
#include "SandboxCommon/Math/Heightmap.h"
#include "Tutorials/RasterLesson.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLHeightmapApp final : public RasterLesson
    {
      public:
        LearnOpenGLHeightmapApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.vulkan.features.fillModeNonSolid = true;
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) float heightScale{};
            alignas(16) int wireframePass{};
        };
        Pass<ProgramParams> _program{{"Heightmap.vert", "Heightmap.frag"}};

      protected:
        Result<> prepareSample() override
        {

            EX_TRY(uploadGeometry(Sandbox::Heightmap::CreateTerrain(), Geometry::VertexFormat::PositionNormal,
                                  _array, _indexCount));
            return {};
        }

        void update(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
        }

        Result<> drawSample() override
        {

            if (width() <= 0 || height() <= 0)
                return {};
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();

            clearColor(0.035f, 0.055f, 0.08f, 1.0f);
            start();
            use(_program);
            _program.params.viewProjection = viewProjection;
            _program.params.heightScale = _heightScale;
            _program.params.wireframePass = false;
            select(_array);
            _program.program.bias = _wireframe;
            EX_TRY(indexed(_indexCount));
            if (_wireframe)
            {

                _program.program.bias = false;
                _program.program.wire = true;
                _program.params.wireframePass = true;
                EX_TRY(indexed(_indexCount));
                _program.program.wire = false;
            }

            end();
            return {};
        }

        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390, 160), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: CPU Heightmap");
            ImGui::SliderFloat("Height scale", &_heightScale, 0.0f, 3.0f);
            ImGui::Checkbox("Wireframe", &_wireframe);
            constexpr int gridSize = Sandbox::Heightmap::GridSize;
            ImGui::Text("CPU grid: %d x %d; triangles: %u", gridSize, gridSize, _indexCount / 3);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::End();
            return {};
        }

      private:
        Camera _camera{glm::vec3(0, 10, 24), glm::vec3(0, 1, 0), -90.0f, -22.0f, 8.0f, 0.12f};
        Mesh _array;

        uint32_t _indexCount{};
        float _heightScale{1.0f};
        bool _wireframe{};
    };
} // namespace Eugenix::Vulkan::Tutorial

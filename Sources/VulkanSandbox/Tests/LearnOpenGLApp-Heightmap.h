#pragma once
#include "SandboxCommon/Math/Heightmap.h"
#include "SandboxCommon/UI/LearnOpenGL/Scene.h"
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
            _program.params.heightScale = _settings.heightScale;
            _program.params.wireframePass = false;
            select(_array);
            _program.program.bias = _settings.wireframe;
            EX_TRY(indexed(_indexCount));
            if (_settings.wireframe)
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
            Sandbox::UI::DrawHeightmap(_settings, _indexCount);
            return {};
        }

      private:
        Camera _camera{glm::vec3(0, 10, 24), glm::vec3(0, 1, 0), -90.0f, -22.0f, 8.0f, 0.12f};
        Mesh _array;

        uint32_t _indexCount{};
        Sandbox::UI::HeightmapSettings _settings;
    };
} // namespace Eugenix::Vulkan::Tutorial

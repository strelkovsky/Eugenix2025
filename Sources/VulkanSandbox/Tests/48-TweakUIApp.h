#pragma once
#include "Tutorials/RasterLesson.h"
#include "SandboxCommon/UI/OGLDev/Camera.h"

namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevTweakUI48App final : public RasterLesson
    {
      public:
        OGLDevTweakUI48App(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.window = {title, 1440, 810};
        }

      private:
        struct alignas(16) ProgramParams
        {
            alignas(16) glm::mat4 model{};
            alignas(16) glm::mat4 viewProjection{};
            alignas(16) glm::vec3 objectColor{};
            alignas(16) glm::vec3 lightColor{};
            alignas(16) glm::vec3 lightPosition{};
            alignas(16) glm::vec3 cameraPosition{};
            alignas(16) float ambient{};
            alignas(16) float diffuseIntensity{};
            alignas(16) float attenuation{};
        };
        Pass<ProgramParams> _program{{"TweakUI.vert", "TweakUI.frag"}};
        struct Shape
        {
            Mesh vao;
            uint32_t count{};
        };

      protected:
        Result<> prepareSample() override
        {
            const std::array shapes = {
                Geometry::CreateBox(2, 2, 2),
                Geometry::CreateSphere(32, 24, 1.25f),
                Geometry::CreatePyramid(2, 2.4f),
                Geometry::CreateCapsule(32, 12, .72f, 1.55f),
                Geometry::CreatePlane(3, 3, 8, 8),
                Geometry::CreateSprite({-1.5f, -1}, {1.5f, 1}),
            };
            static_assert(std::tuple_size_v<decltype(shapes)> == std::tuple_size_v<decltype(_meshes)>);
            for (size_t i = 0; i < shapes.size(); ++i)
            {
                auto& mesh = _meshes[i];
                EX_TRY(uploadGeometry(shapes[i], Geometry::VertexFormat::PositionNormal, mesh.vao, mesh.count));
            }
            return {};
        }
        void update(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.autoRotate)
                _autoAngle = std::fmod(_autoAngle + dt * _settings.speed * 360.0f, 360.0f);
        }
        Result<> drawSample() override
        {
            clearColor(0.045f, 0.065f, 0.095f, 1.0f);
            start();
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            auto model = glm::rotate(glm::mat4(1), glm::radians(_settings.rotation.x), glm::vec3(1, 0, 0));
            model = glm::rotate(model, glm::radians(_settings.rotation.y + _autoAngle), glm::vec3(0, 1, 0));
            model = glm::rotate(model, glm::radians(_settings.rotation.z), glm::vec3(0, 0, 1));
            if (_settings.selectedMesh == 4)
                model = glm::rotate(model, glm::radians(55.0f), glm::vec3(1, 0, 0));
            use(_program);
            _program.params.model = model;
            _program.params.viewProjection = viewProjection;
            _program.params.objectColor = _settings.objectColor;
            _program.params.lightColor = _settings.lightColor;
            _program.params.lightPosition = _settings.lightPosition;
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.ambient = _settings.ambient;
            _program.params.diffuseIntensity = _settings.diffuse;
            _program.params.attenuation = _settings.attenuation;
            auto& mesh = _meshes[static_cast<size_t>(_settings.selectedMesh)];
            select(mesh.vao);
            EX_TRY(indexed(mesh.count));

            end();
            return {};
        }
        Result<> drawGui() override
        {
            Sandbox::UI::DrawTweakUI(_settings, _camera, _autoAngle, _meshes);
            return {};
        }

      private:
        Camera _camera{glm::vec3(0, 0, 7), glm::vec3(0, 1, 0), -90, 0, 3.0f, 0.12f};
        std::array<Shape, 6> _meshes;

        Sandbox::UI::TweakUISettings _settings;
        float _autoAngle{};
    };
} // namespace Eugenix::Vulkan::Tutorial

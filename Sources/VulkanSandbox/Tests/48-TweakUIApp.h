#pragma once
#include "Engine/Geometry/Primitives.h"
#include "Tutorials/RasterLesson.h"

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
        Result<> create(Shape& shape, const std::vector<Geometry::Vertex>& v, const std::vector<uint32_t>& i)
        {
            using Geometry::Vertex;
            shape.count = uint32_t(i.size());
            Buffer* verts{};
            EX_ASSIGN(verts, upload(v));
            EX_TRY(shape.vao.vertices(0, verts, sizeof(Vertex)));
            EX_ASSIGN(shape.vao.indices, upload(i));
            shape.vao.attribute(0, 3, offsetof(Vertex, position));
            shape.vao.attribute(1, 3, offsetof(Vertex, normal));
            return {};
        }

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
                if (!shapes[i])
                    return fail(ErrorKind::Initialization, shapes[i].error());
                EX_TRY(create(_meshes[i], shapes[i]->vertices, shapes[i]->indices));
            }
            return {};
        }
        void update(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_autoRotate)
                _autoAngle = std::fmod(_autoAngle + dt * _speed * 360.0f, 360.0f);
        }
        Result<> drawSample() override
        {
            clearColor(0.045f, 0.065f, 0.095f, 1.0f);
            start();
            const auto viewProjection =
                perspectiveNO(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            auto model = glm::rotate(glm::mat4(1), glm::radians(_rotation.x), glm::vec3(1, 0, 0));
            model = glm::rotate(model, glm::radians(_rotation.y + _autoAngle), glm::vec3(0, 1, 0));
            model = glm::rotate(model, glm::radians(_rotation.z), glm::vec3(0, 0, 1));
            if (_selectedMesh == 4)
                model = glm::rotate(model, glm::radians(55.0f), glm::vec3(1, 0, 0));
            use(_program);
            _program.params.model = model;
            _program.params.viewProjection = viewProjection;
            _program.params.objectColor = _objectColor;
            _program.params.lightColor = _lightColor;
            _program.params.lightPosition = _lightPosition;
            _program.params.cameraPosition = _camera.getCameraPosition();
            _program.params.ambient = _ambient;
            _program.params.diffuseIntensity = _diffuse;
            _program.params.attenuation = _attenuation;
            auto& mesh = _meshes[static_cast<size_t>(_selectedMesh)];
            select(mesh.vao);
            EX_TRY(indexed(mesh.count));

            end();
            return {};
        }
        Result<> drawGui() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(400, 575), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 48: scene controls");
            const char* meshes[] = {"Cube", "Sphere", "Pyramid", "Capsule", "Plane", "Sprite"};
            static_assert(IM_ARRAYSIZE(meshes) == std::tuple_size_v<decltype(_meshes)>);
            ImGui::Combo("Mesh", &_selectedMesh, meshes, IM_ARRAYSIZE(meshes));
            for (int i = 0; i < IM_ARRAYSIZE(meshes); ++i)
                if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_1 + i), false))
                    _selectedMesh = i;
            ImGui::Text("Keys 1-6   %u triangles", _meshes[_selectedMesh].count / 3);
            ImGui::Separator();
            ImGui::TextUnformatted("Object");
            ImGui::ColorEdit3("Object color", &_objectColor.x);
            ImGui::SliderFloat3("Rotation (degrees)", &_rotation.x, -180.0f, 180.0f);
            ImGui::Checkbox("Auto rotate", &_autoRotate);
            ImGui::SliderFloat("Speed (turns/sec)", &_speed, 0.0f, 2.0f, "%.2f");
            if (ImGui::Button("Reset object"))
            {
                _rotation = glm::vec3(0);
                _autoAngle = 0;
                _autoRotate = false;
            }
            ImGui::Separator();
            ImGui::TextUnformatted("Point light");
            ImGui::ColorEdit3("Light color", &_lightColor.x);
            ImGui::SliderFloat3("Light position", &_lightPosition.x, -6.0f, 6.0f);
            ImGui::SliderFloat("Ambient", &_ambient, 0.0f, 1.0f);
            ImGui::SliderFloat("Diffuse intensity", &_diffuse, 0.0f, 3.0f);
            ImGui::SliderFloat("Attenuation", &_attenuation, 0.0f, 0.3f);
            ImGui::Separator();
            ImGui::TextUnformatted("Camera");
            auto position = _camera.getCameraPosition();
            const auto direction = _camera.getCameraDirection();
            if (ImGui::DragFloat3("Camera position", &position.x, 0.05f))
            {
                const float yaw = glm::degrees(std::atan2(direction.z, direction.x));
                const float pitch = glm::degrees(std::asin(glm::clamp(direction.y, -1.0f, 1.0f)));
                _camera = Camera(position, glm::vec3(0, 1, 0), yaw, pitch, 3.0f, 0.12f);
            }
            ImGui::Text("Direction: %.2f %.2f %.2f", direction.x, direction.y, direction.z);
            if (ImGui::Button("Reset camera"))
                _camera = Camera({0, 0, 7}, {0, 1, 0}, -90, 0, 3.0f, 0.12f);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::End();
            return {};
        }

      private:
        Camera _camera{glm::vec3(0, 0, 7), glm::vec3(0, 1, 0), -90, 0, 3.0f, 0.12f};
        std::array<Shape, 6> _meshes;

        glm::vec3 _rotation{10, 25, 0}, _objectColor{0.20f, 0.58f, 0.85f};
        glm::vec3 _lightColor{1, 1, 1}, _lightPosition{3, 4, 5};
        float _autoAngle{}, _speed{0.2f}, _ambient{0.15f}, _diffuse{1.5f}, _attenuation{0.02f};
        int _selectedMesh{};
        bool _autoRotate{true};
    };
} // namespace Eugenix::Vulkan::Tutorial

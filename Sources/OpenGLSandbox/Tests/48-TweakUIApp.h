#pragma once
#include "Engine/Geometry/Primitives.h"

#include <array>
#include <cmath>
#include <cstddef>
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

namespace Eugenix::TweakUI48
{
    using Vertex = Geometry::Vertex;
    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model, viewProjection;
out vec3 worldPosition, worldNormal;
void main() {
    vec4 p=model*vec4(position,1.0);
    worldPosition=p.xyz;
    worldNormal=transpose(inverse(mat3(model)))*normal;
    gl_Position=viewProjection*p;
}
)glsl";
    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition, worldNormal;
uniform vec3 objectColor, lightColor, lightPosition, cameraPosition;
uniform float ambient, diffuseIntensity, attenuation;
out vec4 color;
void main() {
    vec3 n=normalize(worldNormal);
    vec3 offset=lightPosition-worldPosition;
    float distanceToLight=length(offset);
    vec3 l=offset/max(distanceToLight,0.0001);
    vec3 v=normalize(cameraPosition-worldPosition);
    float diffuse=max(dot(n,l),0.0);
    float specular=diffuse>0.0 ? 0.25*pow(max(dot(reflect(-l,n),v),0.0),32.0) : 0.0;
    float falloff=1.0/(1.0+attenuation*distanceToLight*distanceToLight);
    vec3 lit=objectColor*ambient+(objectColor*diffuse+vec3(specular))*lightColor*diffuseIntensity*falloff;
    color=vec4(lit,1.0);
}
)glsl";
    struct Mesh
    {
        Render::OpenGL::Buffer vertices, indices;
        Render::OpenGL::VertexArray vao;
        uint32_t count{};
        void Create(const std::vector<Vertex>& v, const std::vector<uint32_t>& i)
        {
            using namespace Render;
            count = static_cast<uint32_t>(i.size());
            vertices.Create();
            vertices.Storage(Core::MakeData(v));
            indices.Create();
            indices.Storage(Core::MakeData(i));
            vao.Create();
            vao.AttachVertices(0, vertices, sizeof(Vertex));
            vao.AttachIndices(indices);
            vao.Attribute({0, 3, DataType::Float, false, offsetof(Vertex, position)});
            vao.Attribute({1, 3, DataType::Float, false, offsetof(Vertex, normal)});
        }
        void Destroy()
        {
            vao.Destroy();
            vertices.Destroy();
            indices.Destroy();
        }
    };
} // namespace Eugenix::TweakUI48

namespace Eugenix
{
    class OGLDevTweakUI48App final : public SandboxApp
    {
      public:
        OGLDevTweakUI48App() : SandboxApp(1440, 810) {}

      protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(TweakUI48::vertexShader, TweakUI48::fragmentShader);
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
                    return false;
                _meshes[i].Create(shapes[i]->vertices, shapes[i]->indices);
            }
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }
        void onUpdate(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_autoRotate)
                _autoAngle = std::fmod(_autoAngle + dt * _speed * 360.0f, 360.0f);
        }
        void onRender() override
        {
            using namespace Render;
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.045f, 0.065f, 0.095f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            const auto viewProjection =
                glm::perspective(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f) *
                _camera.CalculateViewMatrix();
            auto model = glm::rotate(glm::mat4(1), glm::radians(_rotation.x), glm::vec3(1, 0, 0));
            model = glm::rotate(model, glm::radians(_rotation.y + _autoAngle), glm::vec3(0, 1, 0));
            model = glm::rotate(model, glm::radians(_rotation.z), glm::vec3(0, 0, 1));
            if (_selectedMesh == 4)
                model = glm::rotate(model, glm::radians(55.0f), glm::vec3(1, 0, 0));
            _program.Bind();
            _program.SetUniform("model", model);
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("objectColor", _objectColor);
            _program.SetUniform("lightColor", _lightColor);
            _program.SetUniform("lightPosition", _lightPosition);
            _program.SetUniform("cameraPosition", _camera.getCameraPosition());
            _program.SetUniform("ambient", _ambient);
            _program.SetUniform("diffuseIntensity", _diffuse);
            _program.SetUniform("attenuation", _attenuation);
            auto& mesh = _meshes[static_cast<size_t>(_selectedMesh)];
            mesh.vao.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, mesh.count, DataType::UInt);
        }
        void onDebugUI() override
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
        }
        void onCleanup() override
        {
            for (auto& m : _meshes)
                m.Destroy();
            _program.Destroy();
        }

      private:
        Camera _camera{glm::vec3(0, 0, 7), glm::vec3(0, 1, 0), -90, 0, 3.0f, 0.12f};
        std::array<TweakUI48::Mesh, 6> _meshes;
        Render::OpenGL::ShaderProgram _program;
        glm::vec3 _rotation{10, 25, 0}, _objectColor{0.20f, 0.58f, 0.85f};
        glm::vec3 _lightColor{1, 1, 1}, _lightPosition{3, 4, 5};
        float _autoAngle{}, _speed{0.2f}, _ambient{0.15f}, _diffuse{1.5f}, _attenuation{0.02f};
        int _selectedMesh{};
        bool _autoRotate{true};
    };
} // namespace Eugenix

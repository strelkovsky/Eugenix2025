#pragma once
#include "GeometryUpload.h"
#include "SandboxCommon/UI/OGLDev/Camera.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <glm/gtc/matrix_transform.hpp>
#include "App/SandboxApp.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::TweakUI48
{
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
                auto& mesh = _meshes[i];
                if (!Tutorial::UploadGeometry(shapes[i], Geometry::VertexFormat::PositionNormal,
                                              mesh.vao, mesh.vertices, mesh.indices, mesh.count))
                    return false;
            }
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }
        void onUpdate(float dt) override
        {
            _camera.keyControl(getKeys(), dt);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.autoRotate)
                _autoAngle = std::fmod(_autoAngle + dt * _settings.speed * 360.0f, 360.0f);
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
            auto model = glm::rotate(glm::mat4(1), glm::radians(_settings.rotation.x), glm::vec3(1, 0, 0));
            model = glm::rotate(model, glm::radians(_settings.rotation.y + _autoAngle), glm::vec3(0, 1, 0));
            model = glm::rotate(model, glm::radians(_settings.rotation.z), glm::vec3(0, 0, 1));
            if (_settings.selectedMesh == 4)
                model = glm::rotate(model, glm::radians(55.0f), glm::vec3(1, 0, 0));
            _program.Bind();
            _program.SetUniform("model", model);
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("objectColor", _settings.objectColor);
            _program.SetUniform("lightColor", _settings.lightColor);
            _program.SetUniform("lightPosition", _settings.lightPosition);
            _program.SetUniform("cameraPosition", _camera.getCameraPosition());
            _program.SetUniform("ambient", _settings.ambient);
            _program.SetUniform("diffuseIntensity", _settings.diffuse);
            _program.SetUniform("attenuation", _settings.attenuation);
            auto& mesh = _meshes[static_cast<size_t>(_settings.selectedMesh)];
            mesh.vao.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, mesh.count, DataType::UInt);
        }
        void onDebugUI() override
        {
            Sandbox::UI::DrawTweakUI(_settings, _camera, _autoAngle, _meshes);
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
        Sandbox::UI::TweakUISettings _settings;
        float _autoAngle{};
    };
} // namespace Eugenix

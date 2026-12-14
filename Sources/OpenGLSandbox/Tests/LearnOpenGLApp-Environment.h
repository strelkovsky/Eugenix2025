#pragma once
#include "GeometryUpload.h"
#include "SandboxCommon/Imaging/Environment.h"
#include "TextureUpload.h"
#include <cmath>
#include <cstddef>
#include <imgui.h>
#include "35-DeferredShadingApp.h"
#include "Render/OpenGL/TextureCubemap.h"

namespace Eugenix::LearnEnvironment
{
    inline constexpr std::string_view backgroundVertex=R"glsl(
#version 460 core
out vec2 uv;
void main() { vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2); uv=p; gl_Position=vec4(p*2.0-1.0,0,1); }
)glsl";
    inline constexpr std::string_view backgroundFragment=R"glsl(
#version 460 core
in vec2 uv;
uniform samplerCube environment;
uniform mat4 inverseProjection, inverseView;
out vec4 color;
void main() {
    vec4 v=inverseProjection*vec4(uv*2.0-1.0,1,1);
    vec3 ray=mat3(inverseView)*normalize(v.xyz/v.w);
    color=vec4(texture(environment,ray).rgb,1);
}
)glsl";
    inline constexpr std::string_view objectVertex=R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 viewProjection;
out vec3 worldPosition,worldNormal;
void main() { worldPosition=position; worldNormal=normal; gl_Position=viewProjection*vec4(position,1); }
)glsl";
    inline constexpr std::string_view objectFragment=R"glsl(
#version 460 core
in vec3 worldPosition,worldNormal;
uniform samplerCube environment;
uniform vec3 cameraPosition;
uniform int mode;
uniform float ior;
out vec4 color;
void main() {
    vec3 I=normalize(worldPosition-cameraPosition), N=normalize(worldNormal);
    vec3 direction=mode==0 ? reflect(I,N) : refract(I,N,1.0/ior);
    color=vec4(texture(environment,direction).rgb,1);
}
)glsl";
}
namespace Eugenix
{
    class LearnOpenGLEnvironmentApp final : public SandboxApp
    {
    protected:
        bool onInit() override {
            _background=MakeShaderProgram(LearnEnvironment::backgroundVertex,LearnEnvironment::backgroundFragment);
            _object=MakeShaderProgram(LearnEnvironment::objectVertex,LearnEnvironment::objectFragment);
            if (!Tutorial::UploadGeometry(Geometry::CreateSphere(48, 32, 1.35f), Geometry::VertexFormat::PositionNormal,
                                          _vao, _vertices, _indices, _count))
                return false;
            Tutorial::UploadCubemap(_environment, Sandbox::Environment::ColorCube());
            _screenVao.Create();
            glfwSetInputMode(WindowHandle(),GLFW_CURSOR,GLFW_CURSOR_NORMAL); return true;
        }
        void onUpdate(float dt) override { _camera.keyControl(getKeys(),dt); _camera.mouseControl(getMouseButtons(),getXChange(),getYChange()); }
        void onRender() override {
            using namespace Render;
            const auto view=_camera.CalculateViewMatrix();
            const auto proj=glm::perspective(glm::radians(45.0f),float(width())/float(height()),0.1f,100.0f);
            OpenGL::Commands::Viewport(0,0,width(),height()); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
            glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT); glDisable(GL_DEPTH_TEST);
            _environment.Bind(0); _background.Bind(); _background.SetUniform("environment",0);
            _background.SetUniform("inverseView",glm::inverse(view)); _background.SetUniform("inverseProjection",glm::inverse(proj));
            _screenVao.Bind(); OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3);
            glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); _object.Bind();
            _object.SetUniform("viewProjection",proj*view); _object.SetUniform("cameraPosition",_camera.getCameraPosition());
            _object.SetUniform("environment",0); _object.SetUniform("mode",_mode); _object.SetUniform("ior",_ior);
            _vao.Bind(); OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles,_count,DataType::UInt);
        }
        void onDebugUI() override {
            ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(340,150),ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: environment mapping");
            const char* modes[]={"Reflection","Refraction"}; ImGui::Combo("Mode",&_mode,modes,IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Refractive index",&_ior,1.0f,2.5f,"%.2f");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look"); ImGui::End();
        }
        void onCleanup() override { _vao.Destroy(); _screenVao.Destroy(); _vertices.Destroy(); _indices.Destroy(); _environment.Destroy(); _object.Destroy(); _background.Destroy(); }
    private:
        Camera _camera{glm::vec3(0,0,6),glm::vec3(0,1,0),-90,0,3.0f,0.12f};
        Render::OpenGL::TextureCubemap _environment;
        Render::OpenGL::Buffer _vertices,_indices; Render::OpenGL::VertexArray _vao,_screenVao;
        Render::OpenGL::ShaderProgram _object,_background;
        uint32_t _count{}; int _mode{}; float _ior{1.52f};
    };
}

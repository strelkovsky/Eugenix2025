#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>
#include <imgui.h>
#include "35-DeferredShadingApp.h"
#include "Render/OpenGL/TextureCubemap.h"

namespace Eugenix::LearnEnvironment
{
    struct Vertex { glm::vec3 position, normal; };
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
            createSphere(); createEnvironment(); _screenVao.Create();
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
        void createEnvironment() {
            constexpr int size=64;
            const std::array<std::array<uint8_t,3>,6> colors={{{{235,80,65}},{{60,170,230}},{{100,190,250}},{{120,95,65}},{{230,185,55}},{{110,210,120}}}};
            std::array<Assets::ImageData,6> images;
            for(size_t face=0;face<6;++face) {
                images[face]=Assets::MakeEmptyImage(size,size,4);
                for(int y=0;y<size;++y) for(int x=0;x<size;++x) {
                    float shade=((x/8+y/8)%2) ? 1.0f : 0.45f;
                    auto* p=images[face].pixels.get()+(y*size+x)*4;
                    for(int c=0;c<3;++c) p[c]=uint8_t(colors[face][c]*shade);
                    p[3]=255;
                }
            }
            _environment.Create(); _environment.Storage(images); _environment.Update(images);
            glTextureParameteri(_environment.NativeHandle(),GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTextureParameteri(_environment.NativeHandle(),GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTextureParameteri(_environment.NativeHandle(),GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTextureParameteri(_environment.NativeHandle(),GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glTextureParameteri(_environment.NativeHandle(),GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
        }
        void createSphere() {
            using namespace Render; using LearnEnvironment::Vertex;
            constexpr int rings=32,segments=48; constexpr float pi=3.14159265358979323846f;
            std::vector<Vertex> vertices; std::vector<uint32_t> indices;
            for(int y=0;y<=rings;++y) for(int x=0;x<=segments;++x) {
                float theta=pi*float(y)/rings,phi=2*pi*float(x)/segments;
                glm::vec3 n(std::sin(theta)*std::cos(phi),std::cos(theta),std::sin(theta)*std::sin(phi));
                vertices.push_back({n*1.35f,n});
            }
            for(int y=0;y<rings;++y) for(int x=0;x<segments;++x) {
                uint32_t a=uint32_t(y*(segments+1)+x),b=a+segments+1;
                indices.insert(indices.end(),{a,a+1,b,a+1,b+1,b});
            }
            _count=static_cast<uint32_t>(indices.size());
            _vertices.Create(); _vertices.Storage(Core::MakeData(vertices)); _indices.Create(); _indices.Storage(Core::MakeData(indices));
            _vao.Create(); _vao.AttachVertices(0,_vertices,sizeof(Vertex)); _vao.AttachIndices(_indices);
            _vao.Attribute({0,3,DataType::Float,false,offsetof(Vertex,position)}); _vao.Attribute({1,3,DataType::Float,false,offsetof(Vertex,normal)});
        }
        Camera _camera{glm::vec3(0,0,6),glm::vec3(0,1,0),-90,0,3.0f,0.12f};
        Render::OpenGL::TextureCubemap _environment;
        Render::OpenGL::Buffer _vertices,_indices; Render::OpenGL::VertexArray _vao,_screenVao;
        Render::OpenGL::ShaderProgram _object,_background;
        uint32_t _count{}; int _mode{}; float _ior{1.52f};
    };
}

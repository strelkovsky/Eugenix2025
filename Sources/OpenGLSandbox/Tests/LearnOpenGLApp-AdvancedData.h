#pragma once
#include <array>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <imgui.h>

#include "App/SandboxApp.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::LearnAdvancedData
{
    inline constexpr std::string_view vertex=R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 vertexColor;
uniform float xOffset;
out vec3 colorValue;
void main() { gl_Position=vec4(position.xy+vec2(xOffset,0),position.z,1); colorValue=vertexColor; }
)glsl";
    inline constexpr std::string_view fragment=R"glsl(
#version 460 core
in vec3 colorValue;
out vec4 color;
void main() { color=vec4(colorValue,1); }
)glsl";
}
namespace Eugenix
{
    class LearnOpenGLAdvancedDataApp final : public SandboxApp
    {
    protected:
        bool onInit() override {
            using namespace Render;
            _program=MakeShaderProgram(LearnAdvancedData::vertex,LearnAdvancedData::fragment);
            _source.Create(); _source.Storage({nullptr,totalBytes},GL_DYNAMIC_STORAGE_BIT|GL_MAP_WRITE_BIT);
            _source.Update({positions.data(),positionsBytes},0);
            _copy.Create(); _copy.Storage({nullptr,totalBytes});
            _sourceVao.Create(); _copyVao.Create();
            setupVao(_sourceVao,_source); setupVao(_copyVao,_copy);
            updateColors(); copyBuffer();
            glfwSetInputMode(WindowHandle(),GLFW_CURSOR,GLFW_CURSOR_NORMAL); return true;
        }
        void onRender() override {
            using namespace Render;
            if (_dirty) { updateColors(); _dirty=false; }
            if (_copyPending) { copyBuffer(); _copyPending=false; }
            OpenGL::Commands::Viewport(0,0,width(),height()); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_BLEND);
            glClearColor(0.035f,0.055f,0.09f,1); glClear(GL_COLOR_BUFFER_BIT);
            _program.Bind(); _program.SetUniform("xOffset",-0.48f); _sourceVao.Bind(); OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3);
            _program.SetUniform("xOffset",0.48f); _copyVao.Bind(); OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3);
            glEnable(GL_DEPTH_TEST);
        }
        void onDebugUI() override {
            ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(430,220),ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: advanced buffer data");
            ImGui::TextUnformatted("Left: source buffer | Right: GPU copy");
            if (ImGui::ColorEdit3("Source color",&_color.x)) _dirty=true;
            const char* methods[]={"Buffer subdata","Mapped range"}; ImGui::Combo("Update method",&_method,methods,IM_ARRAYSIZE(methods));
            if (ImGui::Button("Copy source to right")) _copyPending=true;
            ImGui::Text("Positions: %zu bytes; colors: %zu bytes",positionsBytes,colorsBytes);
            ImGui::TextUnformatted("Change source, then copy: right stays unchanged until copied.");
            ImGui::End();
        }
        void onCleanup() override { _sourceVao.Destroy(); _copyVao.Destroy(); _source.Destroy(); _copy.Destroy(); _program.Destroy(); }
    private:
        static constexpr std::array<float,9> positions={-0.35f,-0.45f,0.0f, 0.35f,-0.45f,0.0f, 0.0f,0.45f,0.0f};
        static constexpr size_t positionsBytes=sizeof(positions),colorsBytes=sizeof(positions),totalBytes=positionsBytes+colorsBytes;
        void setupVao(Render::OpenGL::VertexArray& vao,const Render::OpenGL::Buffer& buffer) {
            using namespace Render;
            glVertexArrayVertexBuffer(vao.NativeHandle(),0,buffer.NativeHandle(),0,3*sizeof(float));
            glVertexArrayVertexBuffer(vao.NativeHandle(),1,buffer.NativeHandle(),positionsBytes,3*sizeof(float));
            vao.Attribute({0,3,DataType::Float,false,0,0}); vao.Attribute({1,3,DataType::Float,false,0,1});
        }
        void updateColors() {
            const std::array<float,9> colors={_color.x,_color.y,_color.z, _color.x*0.35f,_color.y*0.35f,_color.z*0.35f, 0.95f,0.95f,0.95f};
            if (_method==0) _source.Update({colors.data(),colorsBytes},static_cast<uint32_t>(positionsBytes));
            else {
                void* mapped=glMapNamedBufferRange(_source.NativeHandle(),positionsBytes,colorsBytes,GL_MAP_WRITE_BIT|GL_MAP_INVALIDATE_RANGE_BIT);
                if (!mapped) throw std::runtime_error("Failed to map source buffer");
                std::memcpy(mapped,colors.data(),colorsBytes);
                if (glUnmapNamedBuffer(_source.NativeHandle())!=GL_TRUE) throw std::runtime_error("Mapped buffer contents became invalid");
            }
        }
        void copyBuffer() { glCopyNamedBufferSubData(_source.NativeHandle(),_copy.NativeHandle(),0,0,totalBytes); }
        Render::OpenGL::Buffer _source,_copy;
        Render::OpenGL::VertexArray _sourceVao,_copyVao;
        Render::OpenGL::ShaderProgram _program;
        glm::vec3 _color{0.12f,0.6f,0.95f}; int _method{}; bool _dirty{},_copyPending{};
    };
}

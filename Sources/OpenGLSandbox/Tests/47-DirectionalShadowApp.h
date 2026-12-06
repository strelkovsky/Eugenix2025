#pragma once

#include "42-ShadowPCFApp.h"

namespace Eugenix::DirectionalShadow47
{
    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec3 worldPos, worldNormal;
in vec4 lightClip;
uniform sampler2DShadow shadowMap;
uniform vec3 lightDirection, tint;
uniform float bias;
uniform bool pcf, showCoverage;
out vec4 color;
void main() {
    vec3 n=normalize(worldNormal);
    vec3 coords=lightClip.xyz/lightClip.w*0.5+0.5;
    bool inside=all(greaterThanEqual(coords,vec3(0))) && all(lessThanEqual(coords,vec3(1)));
    float lit=1.0;
    if (inside) {
        float slopeBias=bias*(1.0+1.5*(1.0-max(dot(n,lightDirection),0.0)));
        float reference=coords.z-slopeBias;
        if (pcf) {
            vec2 texel=1.0/vec2(textureSize(shadowMap,0));
            lit=0.0;
            for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x)
                lit+=texture(shadowMap,vec3(coords.xy+vec2(x,y)*texel,reference))/9.0;
        } else lit=texture(shadowMap,vec3(coords.xy,reference));
    }
    float diffuse=max(dot(n,lightDirection),0.0);
    vec3 result=tint*(0.18+0.82*diffuse*lit);
    if (showCoverage && !inside) result=mix(result,vec3(0.9,0.12,0.7),0.65);
    color=vec4(result,1.0);
}
)glsl";
    inline constexpr std::string_view previewVertex = R"glsl(
#version 460 core
out vec2 uv;
void main() {
    vec2 p=vec2((gl_VertexID << 1) & 2,gl_VertexID & 2);
    uv=p; gl_Position=vec4(p*2.0-1.0,0,1);
}
)glsl";
    inline constexpr std::string_view previewFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D depthMap;
out vec4 color;
void main() {
    float d=texture(depthMap,uv).r;
    color=vec4(vec3(d),1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevDirectionalShadow47App final : public SandboxApp
    {
    protected:
        bool onInit() override {
            _depthProgram=MakeShaderProgram(PCF42::depthVertex,PCF42::depthFragment);
            _sceneProgram=MakeShaderProgram(PCF42::sceneVertex,DirectionalShadow47::sceneFragment);
            _previewProgram=MakeShaderProgram(DirectionalShadow47::previewVertex,DirectionalShadow47::previewFragment);
            _previewProgram.SetUniform("depthMap",1);
            createGeometry(); _screenVao.Create(); _shadowMap.Create(shadowSize);
            // Override the depth texture's comparison mode only for the preview.
            glCreateSamplers(1,&_rawDepthSampler);
            glSamplerParameteri(_rawDepthSampler,GL_TEXTURE_COMPARE_MODE,GL_NONE);
            glSamplerParameteri(_rawDepthSampler,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glSamplerParameteri(_rawDepthSampler,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glSamplerParameteri(_rawDepthSampler,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glSamplerParameteri(_rawDepthSampler,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glfwSetInputMode(WindowHandle(),GLFW_CURSOR,GLFW_CURSOR_NORMAL); return true;
        }
        void onUpdate(float dt) override {
            _camera.keyControl(getKeys(),dt); _camera.mouseControl(getMouseButtons(),getXChange(),getYChange());
            if (_animate) _angle+=dt*0.5f;
        }
        void onRender() override {
            using namespace Render;
            const float az=glm::radians(_azimuth), el=glm::radians(_elevation);
            const glm::vec3 toLight=glm::normalize(glm::vec3(std::cos(el)*std::cos(az),std::sin(el),std::cos(el)*std::sin(az)));
            // The chosen eye anchors a finite light-space box; it is not a physical light position.
            const auto lightVP=glm::ortho(-_extent,_extent,-_extent,_extent,0.1f,35.0f)
                * glm::lookAt(toLight*17.0f,glm::vec3(0),glm::vec3(0,1,0));
            const auto viewVP=glm::perspective(glm::radians(45.0f),float(width())/float(height()),0.1f,100.0f)*_camera.CalculateViewMatrix();
            glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
            _shadowMap.Bind(); OpenGL::Commands::Viewport(0,0,shadowSize,shadowSize);
            glClear(GL_DEPTH_BUFFER_BIT); _depthProgram.Bind(); _depthProgram.SetUniform("lightViewProjection",lightVP);
            _meshVao.Bind(); drawScene(_depthProgram);
            glBindFramebuffer(GL_FRAMEBUFFER,0); OpenGL::Commands::Viewport(0,0,width(),height());
            glClearColor(0.045f,0.065f,0.095f,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            glBindTextureUnit(0,_shadowMap.Texture());
            if (_viewMode==1) {
                glDisable(GL_DEPTH_TEST); glBindTextureUnit(1,_shadowMap.Texture()); glBindSampler(1,_rawDepthSampler);
                _previewProgram.Bind(); _screenVao.Bind();
                OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3);
                glEnable(GL_DEPTH_TEST);
            } else {
                _sceneProgram.Bind(); _sceneProgram.SetUniform("viewProjection",viewVP);
                _sceneProgram.SetUniform("lightViewProjection",lightVP); _sceneProgram.SetUniform("lightDirection",toLight);
                _sceneProgram.SetUniform("shadowMap",0); _sceneProgram.SetUniform("bias",_bias);
                _sceneProgram.SetUniform("pcf",_pcf); _sceneProgram.SetUniform("showCoverage",_coverage);
                _meshVao.Bind(); drawScene(_sceneProgram);
            }
        }
        void onDebugUI() override {
            ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(415,250),ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 47: directional shadows");
            const char* views[]={"Scene","Shadow map depth"};
            ImGui::Combo("View",&_viewMode,views,IM_ARRAYSIZE(views));
            ImGui::SliderFloat("Ortho half-size",&_extent,2.0f,15.0f,"%.1f");
            ImGui::SliderFloat("Light azimuth",&_azimuth,-180.0f,180.0f,"%.0f deg");
            ImGui::SliderFloat("Light elevation",&_elevation,10.0f,85.0f,"%.0f deg");
            ImGui::SliderFloat("Depth bias",&_bias,0.0f,0.01f,"%.4f");
            ImGui::Checkbox("PCF 3x3",&_pcf); ImGui::SameLine(); ImGui::Checkbox("Show uncovered",&_coverage);
            ImGui::Checkbox("Animate object",&_animate);
            ImGui::Text("Shadow map: %d x %d",shadowSize,shadowSize);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look"); ImGui::End();
        }
        void onCleanup() override {
            glUseProgram(0); glBindSampler(1,0); glBindTextureUnit(1,0); if (_rawDepthSampler) glDeleteSamplers(1,&_rawDepthSampler); _rawDepthSampler=0;
            _shadowMap.Destroy(); _meshVao.Destroy(); _screenVao.Destroy(); _vertexBuffer.Destroy(); _indexBuffer.Destroy();
            _depthProgram.Destroy(); _sceneProgram.Destroy(); _previewProgram.Destroy();
        }
    private:
        void drawObject(Render::OpenGL::ShaderProgram& program,const glm::mat4& model,const glm::vec3& color) {
            program.SetUniform("model",model); program.SetUniform("tint",color);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles,_indexCount,Render::DataType::UInt);
        }
        void drawScene(Render::OpenGL::ShaderProgram& program) {
            const auto transform=[](glm::vec3 p,glm::vec3 s,float angle=0.0f) {
                auto m=glm::translate(glm::mat4(1),p); m=glm::rotate(m,angle,glm::vec3(0,1,0)); return glm::scale(m,s);
            };
            drawObject(program,transform({0,-1.15f,0},{9,0.15f,7}),{0.57f,0.62f,0.68f});
            drawObject(program,transform({-3.5f,0.0f,-1.0f},{0.6f,1.0f,0.6f},_angle),{0.88f,0.38f,0.14f});
            drawObject(program,transform({0.0f,-0.25f,0.0f},{0.75f,0.75f,0.75f},0.3f),{0.18f,0.51f,0.83f});
            drawObject(program,transform({3.5f,-0.45f,-1.6f},{0.5f,0.55f,0.5f},0.1f),{0.42f,0.74f,0.30f});
            drawObject(program,transform({2.0f,-0.65f,3.0f},{0.3f,0.35f,0.3f},0.5f),{0.74f,0.40f,0.72f});
        }
        void createGeometry()
        {
            using namespace Render;
            using Deferred35::Vertex;
            const std::array<glm::vec3, 6> normals = {{{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}}};
            const std::array<glm::vec3, 6> tangents = {{{0,1,0}, {0,1,0}, {0,0,1}, {0,0,1}, {1,0,0}, {1,0,0}}};
            const std::array<glm::vec2, 4> uvs = {{{0,0}, {1,0}, {1,1}, {0,1}}};
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face], u = tangents[face], v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = {n-u-v, n+u-v, n+u+v, n-u+v};
                const auto first = static_cast<uint32_t>(vertices.size());
                for (size_t i = 0; i < corners.size(); ++i) vertices.push_back({corners[i], n, uvs[i]});
                indices.insert(indices.end(), {first, first+1, first+2, first, first+2, first+3});
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _vertexBuffer.Create(); _vertexBuffer.Storage(Core::MakeData(vertices));
            _indexBuffer.Create(); _indexBuffer.Storage(Core::MakeData(indices));
            _meshVao.Create(); _meshVao.AttachVertices(0, _vertexBuffer, sizeof(Vertex));
            _meshVao.AttachIndices(_indexBuffer);
            _meshVao.Attribute({0, 3, DataType::Float, false, offsetof(Vertex, position)});
            _meshVao.Attribute({1, 3, DataType::Float, false, offsetof(Vertex, normal)});
            _meshVao.Attribute({2, 2, DataType::Float, false, offsetof(Vertex, uv)});
        }

        static constexpr int shadowSize=256;
        Camera _camera{glm::vec3(7,7,13),glm::vec3(0,1,0),-118.0f,-25.0f,4.0f,0.12f};
        PCF42::ShadowMap _shadowMap;
        Render::OpenGL::Buffer _vertexBuffer,_indexBuffer;
        Render::OpenGL::VertexArray _meshVao,_screenVao;
        Render::OpenGL::ShaderProgram _depthProgram,_sceneProgram,_previewProgram;
        uint32_t _indexCount{};
        GLuint _rawDepthSampler{};
        float _angle{},_extent{7.0f},_azimuth{130.0f},_elevation{55.0f},_bias{0.003f};
        int _viewMode{};
        bool _pcf{false},_coverage{false},_animate{true};
    };
}

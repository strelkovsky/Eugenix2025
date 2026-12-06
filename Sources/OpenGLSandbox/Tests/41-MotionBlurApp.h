#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>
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

namespace Eugenix::MotionBlur41
{
    struct Vertex { glm::vec3 position; glm::vec2 uv; float weight; };
    inline constexpr std::string_view sceneVertex = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
layout(location=2) in float weight;
uniform mat4 currentMVP, previousMVP;
uniform mat4 bone, previousBone;
out vec2 texCoord;
out vec4 currentClip, previousClip;
void main() {
    vec4 p = vec4(position, 1.0);
    vec4 currentPosition = mix(p, bone * p, weight);
    vec4 previousPosition = mix(p, previousBone * p, weight);
    currentClip = currentMVP * currentPosition;
    previousClip = previousMVP * previousPosition;
    gl_Position = currentClip;
    texCoord = uv;
}
)glsl";
    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec2 texCoord;
in vec4 currentClip, previousClip;
uniform vec3 tint;
layout(location=0) out vec4 sceneColor;
layout(location=1) out vec2 velocity;
void main() {
    float checker = mod(floor(texCoord.x * 16.0) + floor(texCoord.y * 4.0), 2.0);
    sceneColor = vec4(tint * mix(0.35, 1.0, checker), 1.0);
    // UV displacement, not NDC displacement: the scale factor is one half.
    velocity = previousClip.w > 0.0001 && currentClip.w > 0.0001
        ? 0.5 * (currentClip.xy / currentClip.w - previousClip.xy / previousClip.w)
        : vec2(0.0);
}
)glsl";
    inline constexpr std::string_view screenVertex = R"glsl(
#version 460 core
out vec2 uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";
    inline constexpr std::string_view screenFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D sceneTexture, velocityTexture;
uniform float strength, frameScale;
uniform int mode;
out vec4 color;
void main() {
    vec2 motion = texture(velocityTexture, uv).xy;
    if (mode == 2) { color = vec4(vec3(0.5 + motion.x * 15.0, 0.5 + motion.y * 15.0, 0.5), 1.0); return; }
    if (mode == 1) { color = texture(sceneTexture, uv); return; }
    vec2 stepUV = motion * strength * frameScale;
    float limit = 0.12;
    float magnitude = length(stepUV);
    if (magnitude > limit) stepUV *= limit / magnitude;
    vec3 sum = vec3(0.0);
    float total = 0.0;
    const int samples = 12;
    for (int i=0; i<samples; ++i) {
        float t = float(i) / float(samples - 1);
        float w = 1.0 - 0.75 * t;
        vec2 sampleUV = clamp(uv - stepUV * t, vec2(0.0), vec2(1.0));
        sum += texture(sceneTexture, sampleUV).rgb * w;
        total += w;
    }
    color = vec4(sum / total, 1.0);
}
)glsl";
    class Targets final
    {
    public:
        Targets() = default;
        Targets(const Targets&) = delete;
        Targets& operator=(const Targets&) = delete;
        void Resize(int width, int height) {
            if (width <= 0 || height <= 0 || (_fbo && _width == width && _height == height)) return;
            Targets next;
            try { next.create(width, height); } catch (...) { next.Destroy(); throw; }
            std::swap(_fbo,next._fbo); std::swap(_depth,next._depth);
            std::swap(_color,next._color); std::swap(_velocity,next._velocity);
            std::swap(_width,next._width); std::swap(_height,next._height);
            next.Destroy();
        }
        void Bind() const { glBindFramebuffer(GL_FRAMEBUFFER, _fbo); }
        GLuint Color() const { return _color; }
        GLuint Velocity() const { return _velocity; }
        void Destroy() {
            if (_fbo) glDeleteFramebuffers(1, &_fbo);
            if (_depth) glDeleteRenderbuffers(1, &_depth);
            if (_color) glDeleteTextures(1, &_color);
            if (_velocity) glDeleteTextures(1, &_velocity);
            _fbo = _depth = _color = _velocity = 0; _width = _height = 0;
        }
    private:
        void create(int width, int height) {
            _width=width; _height=height;
            glCreateFramebuffers(1, &_fbo);
            glCreateTextures(GL_TEXTURE_2D,1,&_color); glTextureStorage2D(_color,1,GL_RGBA16F,width,height);
            glTextureParameteri(_color,GL_TEXTURE_MIN_FILTER,GL_LINEAR); glTextureParameteri(_color,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTextureParameteri(_color,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTextureParameteri(_color,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glCreateTextures(GL_TEXTURE_2D,1,&_velocity); glTextureStorage2D(_velocity,1,GL_RG16F,width,height);
            glTextureParameteri(_velocity,GL_TEXTURE_MIN_FILTER,GL_NEAREST); glTextureParameteri(_velocity,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTextureParameteri(_velocity,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTextureParameteri(_velocity,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glNamedFramebufferTexture(_fbo,GL_COLOR_ATTACHMENT0,_color,0); glNamedFramebufferTexture(_fbo,GL_COLOR_ATTACHMENT1,_velocity,0);
            constexpr GLenum drawBuffers[] = {GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};
            glNamedFramebufferDrawBuffers(_fbo,2,drawBuffers);
            glCreateRenderbuffers(1,&_depth); glNamedRenderbufferStorage(_depth,GL_DEPTH_COMPONENT24,width,height);
            glNamedFramebufferRenderbuffer(_fbo,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,_depth);
            if (glCheckNamedFramebufferStatus(_fbo,GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
                throw std::runtime_error("Failed to create motion blur framebuffer");
        }
        GLuint _fbo{},_depth{},_color{},_velocity{};
        int _width{},_height{};
    };
}

namespace Eugenix
{
    class OGLDevMotionBlur41App final : public SandboxApp
    {
    protected:
        bool onInit() override {
            _scene = MakeShaderProgram(MotionBlur41::sceneVertex, MotionBlur41::sceneFragment);
            _screen = MakeShaderProgram(MotionBlur41::screenVertex, MotionBlur41::screenFragment);
            createMesh(); _screenVao.Create(); _targets.Resize(width(),height());
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }
        void onUpdate(float dt) override {
            _camera.keyControl(getKeys(),dt); _camera.mouseControl(getMouseButtons(),getXChange(),getYChange());
            _frameTime = dt;
            if (_animate) _time += dt;
        }
        void onResize() override { _resizePending=true; _historyValid=false; }
        void onRender() override {
            using namespace Render;
            if (_resizePending) { _targets.Resize(width(),height()); _resizePending=false; }
            const auto viewProjection = glm::perspective(glm::radians(45.0f),float(width())/float(height()),0.1f,100.0f) * _camera.CalculateViewMatrix();
            const auto model = glm::translate(glm::mat4(1),glm::vec3(0,0.8f*std::sin(_time*2.0f),0));
            const auto bone = glm::rotate(glm::mat4(1),0.9f*std::sin(_time*3.2f),glm::vec3(0,0,1));
            const auto currentMVP = viewProjection * model;
            if (!_historyValid) { _previousMVP=currentMVP; _previousBone=bone; _previousViewProjection=viewProjection; }
            _targets.Bind(); OpenGL::Commands::Viewport(0,0,width(),height());
            glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE);
            const float background[] = {0.025f,0.035f,0.055f,1.0f};
            const float zero[] = {0,0,0,0};
            glClearBufferfv(GL_COLOR,0,background); glClearBufferfv(GL_COLOR,1,zero); glClear(GL_DEPTH_BUFFER_BIT);
            _scene.Bind(); _vao.Bind();
            // A stationary reference surface also records camera motion.
            const auto wall = glm::translate(glm::mat4(1),glm::vec3(0,0,-1.5f)) * glm::scale(glm::mat4(1),glm::vec3(1.7f,3.8f,1));
            _scene.SetUniform("currentMVP",viewProjection*wall); _scene.SetUniform("previousMVP",_previousViewProjection*wall);
            _scene.SetUniform("bone",glm::mat4(1)); _scene.SetUniform("previousBone",glm::mat4(1));
            _scene.SetUniform("tint",glm::vec3(0.12f,0.17f,0.23f));
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles,_indexCount,DataType::UInt);
            _scene.SetUniform("currentMVP",currentMVP); _scene.SetUniform("previousMVP",_previousMVP);
            _scene.SetUniform("bone",bone); _scene.SetUniform("previousBone",_previousBone);
            _scene.SetUniform("tint",glm::vec3(0.92f,0.42f,0.08f));
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles,_indexCount,DataType::UInt);
            _previousMVP=currentMVP; _previousBone=bone; _previousViewProjection=viewProjection; _historyValid=true;
            glBindFramebuffer(GL_FRAMEBUFFER,0); glDisable(GL_DEPTH_TEST);
            _screen.Bind(); _screen.SetUniform("sceneTexture",0); _screen.SetUniform("velocityTexture",1);
            _screen.SetUniform("mode",_mode); _screen.SetUniform("strength",_strength);
            // Scale inter-frame displacement to a fixed 1/60 s shutter; avoid huge jumps after stalls.
            _screen.SetUniform("frameScale", _frameTime > 0.0001f ? std::min(4.0f,1.0f/(60.0f*_frameTime)) : 0.0f);
            glBindTextureUnit(0,_targets.Color()); glBindTextureUnit(1,_targets.Velocity());
            _screenVao.Bind(); OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3);
            glEnable(GL_DEPTH_TEST);
        }
        void onDebugUI() override {
            ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(400,190),ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 41: object motion blur");
            const char* modes[] = {"Motion blur","Original color","Motion vectors"};
            ImGui::Combo("View",&_mode,modes,IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Blur strength",&_strength,0.0f,4.0f);
            ImGui::Checkbox("Animate object and bones",&_animate);
            ImGui::TextUnformatted("Velocity: red = X, green = Y, gray = zero.");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look.");
            ImGui::End();
        }
        void onCleanup() override {
            _targets.Destroy(); _vao.Destroy(); _screenVao.Destroy(); _vertices.Destroy(); _indices.Destroy();
            _scene.Destroy(); _screen.Destroy();
        }
    private:
        void createMesh() {
            using namespace Render;
            std::vector<MotionBlur41::Vertex> vertices;
            std::vector<uint32_t> indices;
            constexpr int segments=64;
            for (int i=0;i<=segments;++i) {
                const float u=float(i)/segments, x=-2.0f+4.0f*u;
                const float weight=std::clamp((x+0.25f)/0.5f,0.0f,1.0f);
                vertices.push_back({{x,-0.45f,0},{u,0},weight});
                vertices.push_back({{x, 0.45f,0},{u,1},weight});
            }
            for (int i=0;i<segments;++i) {
                const uint32_t a=uint32_t(i*2); indices.insert(indices.end(),{a,a+2,a+1,a+1,a+2,a+3});
            }
            _indexCount=static_cast<uint32_t>(indices.size());
            _vertices.Create(); _vertices.Storage(Core::MakeData(vertices));
            _indices.Create(); _indices.Storage(Core::MakeData(indices));
            _vao.Create(); _vao.AttachVertices(0,_vertices,sizeof(MotionBlur41::Vertex)); _vao.AttachIndices(_indices);
            _vao.Attribute({0,3,DataType::Float,false,offsetof(MotionBlur41::Vertex,position)});
            _vao.Attribute({1,2,DataType::Float,false,offsetof(MotionBlur41::Vertex,uv)});
            _vao.Attribute({2,1,DataType::Float,false,offsetof(MotionBlur41::Vertex,weight)});
        }
        Camera _camera{glm::vec3(0,0,7),glm::vec3(0,1,0),-90,0,4.0f,0.12f};
        MotionBlur41::Targets _targets;
        Render::OpenGL::Buffer _vertices,_indices;
        Render::OpenGL::VertexArray _vao,_screenVao;
        Render::OpenGL::ShaderProgram _scene,_screen;
        glm::mat4 _previousMVP{1},_previousBone{1},_previousViewProjection{1};
        uint32_t _indexCount{};
        float _time{},_frameTime{1.0f/60.0f},_strength{2.0f};
        int _mode{};
        bool _animate{true},_resizePending{},_historyValid{};
    };
}

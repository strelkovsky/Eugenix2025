#pragma once

#include "TutorialSupport/FullscreenTriangle.h"
#include "TutorialSupport/SSAOKernel.h"
#include "TutorialSupport/SSAORoom.h"
#include "TutorialSupport/SSAOTargets.h"

#include <random>
#include <string_view>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "TestUtils.h"

namespace Eugenix::SSAO45
{
    inline constexpr std::string_view geometryVertex = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model, view, projection;
out vec3 viewPosition, viewNormal;
void main() {
    mat4 mv=view*model;
    vec4 p=mv*vec4(position,1.0);
    viewPosition=p.xyz;
    viewNormal=transpose(inverse(mat3(mv)))*normal;
    gl_Position=projection*p;
}
)glsl";
    inline constexpr std::string_view geometryFragment = R"glsl(
#version 460 core
in vec3 viewPosition, viewNormal;
uniform vec3 tint;
layout(location=0) out vec4 positionOut;
layout(location=1) out vec4 normalOut;
layout(location=2) out vec4 colorOut;
void main() {
    positionOut=vec4(viewPosition,1.0);
    normalOut=vec4(normalize(viewNormal),1.0);
    colorOut=vec4(tint,1.0);
}
)glsl";
    inline constexpr std::string_view aoFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D positions, normals;
uniform mat4 projection;
uniform vec3 kernel[32];
uniform float radius, bias;
out float ao;
void main() {
    vec4 pos=texture(positions,uv);
    if (pos.a < 0.5) { ao=1.0; return; }
    vec3 n=normalize(texture(normals,uv).xyz);
    // Stable per-pixel rotation spreads the finite kernel's banding into noise.
    float angle=6.2831853*fract(sin(dot(gl_FragCoord.xy,vec2(12.9898,78.233)))*43758.5453);
    vec3 refAxis=abs(n.z)<0.999 ? vec3(0,0,1) : vec3(0,1,0);
    vec3 tangent=normalize(cross(refAxis,n));
    vec3 bitangent=cross(n,tangent);
    vec3 rotatedTangent=tangent*cos(angle)+bitangent*sin(angle);
    mat3 tbn=mat3(rotatedTangent,cross(n,rotatedTangent),n);
    float blocked=0.0;
    for (int i=0;i<32;++i) {
        vec3 samplePosition=pos.xyz+tbn*kernel[i]*radius;
        vec4 projected=projection*vec4(samplePosition,1.0);
        if (projected.w<=0.0) continue;
        vec2 sampleUV=projected.xy/projected.w*0.5+0.5;
        if (any(lessThan(sampleUV,vec2(0))) || any(greaterThan(sampleUV,vec2(1)))) continue;
        vec4 neighbor=texture(positions,sampleUV);
        if (neighbor.a<0.5) continue;
        float range=smoothstep(0.0,1.0,radius/max(abs(pos.z-neighbor.z),0.0001));
        blocked += (neighbor.z >= samplePosition.z + bias ? 1.0 : 0.0)*range;
    }
    ao=clamp(1.0-blocked/32.0,0.0,1.0);
}
)glsl";
    inline constexpr std::string_view blurFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D aoTexture, positions, normals;
uniform float radius;
out float ao;
void main() {
    vec4 center=texture(positions,uv);
    if (center.a<0.5) { ao=1.0; return; }
    vec3 n=normalize(texture(normals,uv).xyz);
    vec2 texel=1.0/vec2(textureSize(aoTexture,0));
    float sum=0.0, total=0.0;
    for (int y=-2;y<=2;++y) for (int x=-2;x<=2;++x) {
        vec2 coord=uv+vec2(x,y)*texel;
        if (any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) continue;
        vec4 p=texture(positions,coord);
        if (p.a<0.5) continue;
        vec3 nn=normalize(texture(normals,coord).xyz);
        float weight=exp(-0.25*float(x*x+y*y))*exp(-abs(center.z-p.z)*8.0/max(radius,0.001))*pow(max(dot(n,nn),0.0),8.0);
        sum+=texture(aoTexture,coord).r*weight; total+=weight;
    }
    ao=total>0.0 ? sum/total : 1.0;
}
)glsl";
    inline constexpr std::string_view finalFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D positions,normals,albedo,rawAO,blurredAO;
uniform mat4 view;
uniform int mode;
uniform float intensity,screenWidth;
out vec4 color;
void main() {
    vec4 p=texture(positions,uv);
    if (p.a<0.5) { color=vec4(0.035,0.05,0.075,1); return; }
    float ao=texture(blurredAO,uv).r;
    if (mode==2 || mode==3) {
        float value=mode==2 ? texture(rawAO,uv).r : ao;
        color=vec4(vec3(value),1); return;
    }
    vec3 n=normalize(texture(normals,uv).xyz);
    vec3 l=normalize(mat3(view)*normalize(vec3(-0.4,1.0,0.5)));
    float diffuse=max(dot(n,l),0.0);
    bool enabled=mode==0 || (mode==4 && gl_FragCoord.x>=screenWidth*0.5);
    float ambient=0.5*(enabled ? mix(1.0,ao,intensity) : 1.0);
    vec3 result=texture(albedo,uv).rgb*(ambient+0.45*diffuse);
    if (mode==4 && abs(gl_FragCoord.x-screenWidth*0.5)<1.0) result=vec3(1);
    color=vec4(result,1);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevSSAO45App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _geometry = MakeShaderProgram(SSAO45::geometryVertex, SSAO45::geometryFragment);
            _ao = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, SSAO45::aoFragment);
            _blur = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, SSAO45::blurFragment);
            _final = MakeShaderProgram(Tutorial::fullscreenTriangleVertex, SSAO45::finalFragment);
            std::mt19937 random(45);
            Tutorial::UploadSSAOKernel(_ao, 32, random);
            createGeometry();
            _screenVao.Create();
            _targets.Resize(width(), height());
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }
        void onUpdate(float dt) override {
            _camera.keyControl(getKeys(),dt); _camera.mouseControl(getMouseButtons(),getXChange(),getYChange());
            if (_animate) _time+=dt;
        }
        void onResize() override { _resizePending=true; }
        void onRender() override {
            using namespace Render;
            if (_resizePending) { _targets.Resize(width(),height()); _resizePending=false; }
            const auto view=_camera.CalculateViewMatrix();
            const auto projection=glm::perspective(glm::radians(45.0f),float(width())/float(height()),0.1f,100.0f);
            OpenGL::Commands::Viewport(0,0,width(),height());
            _targets.Geometry(); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
            glClearColor(0,0,0,0); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            _geometry.Bind(); _geometry.SetUniform("view",view); _geometry.SetUniform("projection",projection);
            Tutorial::DrawTintedScene(Tutorial::MakeSSAORoom(_mesh, _time * 0.4f), _geometry);
            glDisable(GL_DEPTH_TEST);
            glBindTextureUnit(0,_targets.Position()); glBindTextureUnit(1,_targets.Normal());
            _targets.AO(); _ao.Bind(); _ao.SetUniform("positions",0); _ao.SetUniform("normals",1);
            _ao.SetUniform("projection",projection); _ao.SetUniform("radius",_radius); _ao.SetUniform("bias",_bias);
            Tutorial::DrawFullscreenTriangle(_screenVao.NativeHandle());
            _targets.Blur(); _blur.Bind(); _blur.SetUniform("positions",0); _blur.SetUniform("normals",1);
            glBindTextureUnit(2,_targets.Raw()); _blur.SetUniform("aoTexture",2); _blur.SetUniform("radius",_radius);
            Tutorial::DrawFullscreenTriangle(_screenVao.NativeHandle());
            glBindFramebuffer(GL_FRAMEBUFFER,0); _final.Bind();
            glBindTextureUnit(2,_targets.Color()); glBindTextureUnit(3,_targets.Raw()); glBindTextureUnit(4,_targets.Blurred());
            _final.SetUniform("positions",0); _final.SetUniform("normals",1); _final.SetUniform("albedo",2);
            _final.SetUniform("rawAO",3); _final.SetUniform("blurredAO",4); _final.SetUniform("view",view);
            _final.SetUniform("mode",_mode); _final.SetUniform("intensity",_intensity); _final.SetUniform("screenWidth",float(width()));
            Tutorial::DrawFullscreenTriangle(_screenVao.NativeHandle());
            glEnable(GL_DEPTH_TEST);
        }
        void onDebugUI() override {
            ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390,210),ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 45: SSAO");
            const char* views[]={"SSAO on","SSAO off","Raw AO","Blurred AO","Split: off | on"};
            ImGui::Combo("View",&_mode,views,IM_ARRAYSIZE(views));
            ImGui::SliderFloat("Radius",&_radius,0.1f,2.0f);
            ImGui::SliderFloat("Bias",&_bias,0.0f,0.15f);
            ImGui::SliderFloat("Intensity",&_intensity,0.0f,1.0f);
            ImGui::Checkbox("Animate object",&_animate);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look"); ImGui::End();
        }
        void onCleanup() override {
            _targets.Destroy(); _mesh.Destroy(); _screenVao.Destroy();
            _geometry.Destroy(); _ao.Destroy(); _blur.Destroy(); _final.Destroy();
        }
    private:
        void createGeometry()
        {
            _mesh.Create(Tutorial::MakeCube(), Tutorial::PositionNormalUV);
        }

        Camera _camera{glm::vec3(6,5,9),glm::vec3(0,1,0),-123.0f,-24.0f,4.0f,0.12f};
        Tutorial::SSAOTargets _targets{ Tutorial::SSAOTargets::PositionSource::ViewPositionTexture };
        Tutorial::Mesh _mesh;
        Render::OpenGL::VertexArray _screenVao;
        Render::OpenGL::ShaderProgram _geometry,_ao,_blur,_final;
        float _time{},_radius{0.8f},_bias{0.025f},_intensity{1.0f};
        int _mode{4};
        bool _animate{true},_resizePending{};
    };
}

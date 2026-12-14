#pragma once
#include "GeometryUpload.h"
#include "SandboxCommon/Scenes/Shadows.h"
#include "SceneDrawing.h"
#include "SandboxCommon/UI/OGLDev/Shadows.h"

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
            if (!Tutorial::UploadGeometry(Geometry::CreateBox(2, 2, 2), Geometry::VertexFormat::Textured,
                                          _meshVao, _vertexBuffer, _indexBuffer, _indexCount))
                return false;
            _screenVao.Create();
            _shadowMap.Create(shadowSize);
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
            if (_settings.animate) _angle+=dt*0.5f;
        }
        void onRender() override {
            const auto objects = Sandbox::Scenes::DirectionalShadowScene(_angle);

            using namespace Render;
            const float az=glm::radians(_settings.azimuth), el=glm::radians(_settings.elevation);
            const glm::vec3 toLight=glm::normalize(glm::vec3(std::cos(el)*std::cos(az),std::sin(el),std::cos(el)*std::sin(az)));
            // The chosen eye anchors a finite light-space box; it is not a physical light position.
            const auto lightVP = glm::ortho(-_settings.extent, _settings.extent, -_settings.extent,
                                            _settings.extent, 0.1f, 35.0f) *
                                 glm::lookAt(toLight * 17.0f, glm::vec3(0), glm::vec3(0, 1, 0));
            const auto viewVP=glm::perspective(glm::radians(45.0f),float(width())/float(height()),0.1f,100.0f)*_camera.CalculateViewMatrix();
            glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
            _shadowMap.Bind(); OpenGL::Commands::Viewport(0,0,shadowSize,shadowSize);
            glClear(GL_DEPTH_BUFFER_BIT); _depthProgram.Bind(); _depthProgram.SetUniform("lightViewProjection",lightVP);
            _meshVao.Bind();
            Tutorial::DrawTintedScene(_depthProgram, objects, _indexCount);
            glBindFramebuffer(GL_FRAMEBUFFER,0); OpenGL::Commands::Viewport(0,0,width(),height());
            glClearColor(0.045f,0.065f,0.095f,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            glBindTextureUnit(0,_shadowMap.Texture());
            if (_settings.viewMode == 1)
            {
                glDisable(GL_DEPTH_TEST); glBindTextureUnit(1,_shadowMap.Texture()); glBindSampler(1,_rawDepthSampler);
                _previewProgram.Bind(); _screenVao.Bind();
                OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3);
                glEnable(GL_DEPTH_TEST);
            }
            else
            {
                _sceneProgram.Bind(); _sceneProgram.SetUniform("viewProjection",viewVP);
                _sceneProgram.SetUniform("lightViewProjection",lightVP); _sceneProgram.SetUniform("lightDirection",toLight);
                _sceneProgram.SetUniform("shadowMap", 0);
                _sceneProgram.SetUniform("bias", _settings.bias);
                _sceneProgram.SetUniform("pcf", _settings.pcf);
                _sceneProgram.SetUniform("showCoverage", _settings.coverage);
                _meshVao.Bind();
            Tutorial::DrawTintedScene(_sceneProgram, objects, _indexCount);
            }
        }
        void onDebugUI() override
        {
            Sandbox::UI::DrawDirectionalShadow(_settings, shadowSize);
        }
        void onCleanup() override {
            glUseProgram(0); glBindSampler(1,0); glBindTextureUnit(1,0); if (_rawDepthSampler) glDeleteSamplers(1,&_rawDepthSampler); _rawDepthSampler=0;
            _shadowMap.Destroy(); _meshVao.Destroy(); _screenVao.Destroy(); _vertexBuffer.Destroy(); _indexBuffer.Destroy();
            _depthProgram.Destroy(); _sceneProgram.Destroy(); _previewProgram.Destroy();
        }
    private:
        static constexpr int shadowSize=256;
        Camera _camera{glm::vec3(7,7,13),glm::vec3(0,1,0),-118.0f,-25.0f,4.0f,0.12f};
        PCF42::ShadowMap _shadowMap;
        Render::OpenGL::Buffer _vertexBuffer,_indexBuffer;
        Render::OpenGL::VertexArray _meshVao,_screenVao;
        Render::OpenGL::ShaderProgram _depthProgram,_sceneProgram,_previewProgram;
        uint32_t _indexCount{};
        GLuint _rawDepthSampler{};
        Sandbox::UI::DirectionalShadowSettings _settings;
        float _angle{};
    };
}

#pragma once

#include "42-ShadowPCFApp.h"

namespace Eugenix::PointShadow43
{
    inline constexpr std::string_view shadowVertex = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
uniform mat4 model, lightViewProjection;
out vec3 worldPosition;
void main() {
    vec4 p = model * vec4(position,1.0);
    worldPosition = p.xyz;
    gl_Position = lightViewProjection * p;
}
)glsl";
    inline constexpr std::string_view shadowFragment = R"glsl(
#version 460 core
in vec3 worldPosition;
uniform vec3 lightPosition;
layout(location=0) out float distanceToLight;
void main() { distanceToLight = length(worldPosition - lightPosition); }
)glsl";
    inline constexpr std::string_view sceneVertex = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model, viewProjection;
out vec3 worldPosition, worldNormal;
void main() {
    vec4 p = model * vec4(position,1.0);
    worldPosition = p.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    gl_Position = viewProjection * p;
}
)glsl";
    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec3 worldPosition, worldNormal;
uniform samplerCube shadowMap;
uniform vec3 lightPosition, tint;
uniform float bias, lightFar;
uniform bool shadows, marker;
out vec4 color;
void main() {
    if (marker) { color = vec4(1.0,0.8,0.23,1.0); return; }
    vec3 fromLight = worldPosition - lightPosition;
    float distanceToLight = length(fromLight);
    vec3 toLight = -fromLight / max(distanceToLight,0.0001);
    vec3 n = normalize(worldNormal);
    float diffuse = max(dot(n,toLight),0.0);
    float visibility = 1.0;
    if (shadows && distanceToLight < lightFar) {
        float storedDistance = texture(shadowMap,fromLight).r;
        float slopeBias = bias * (1.0 + 1.5 * (1.0 - diffuse));
        visibility = distanceToLight - slopeBias <= storedDistance ? 1.0 : 0.0;
    }
    float attenuation = 1.0 / (1.0 + 0.10 * distanceToLight + 0.055 * distanceToLight * distanceToLight);
    color = vec4(tint * (0.12 + visibility * diffuse * attenuation * 2.2),1.0);
}
)glsl";
    inline constexpr std::string_view previewVertex = R"glsl(
#version 460 core
out vec2 uv;
void main() {
    vec2 p=vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv=p; gl_Position=vec4(p*2.0-1.0,0,1);
}
)glsl";
    inline constexpr std::string_view previewFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform samplerCube shadowMap;
uniform int face;
uniform float lightFar;
out vec4 color;
void main() {
    vec2 p=uv*2.0-1.0;
    vec3 dir;
    if (face==0) dir=vec3(1,-p.y,-p.x);
    else if (face==1) dir=vec3(-1,-p.y,p.x);
    else if (face==2) dir=vec3(p.x,1,p.y);
    else if (face==3) dir=vec3(p.x,-1,-p.y);
    else if (face==4) dir=vec3(p.x,-p.y,1);
    else dir=vec3(-p.x,-p.y,-1);
    float d=texture(shadowMap,dir).r;
    float gray=clamp(d / lightFar,0.0,1.0);
    color=vec4(vec3(gray),1.0);
}
)glsl";
    class ShadowCube final
    {
    public:
        ShadowCube() = default;
        ShadowCube(const ShadowCube&) = delete;
        ShadowCube& operator=(const ShadowCube&) = delete;
        void Create(int size) {
            glCreateFramebuffers(1,&_fbo);
            glCreateTextures(GL_TEXTURE_CUBE_MAP,1,&_distance);
            glTextureStorage2D(_distance,1,GL_R32F,size,size);
            glTextureParameteri(_distance,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTextureParameteri(_distance,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTextureParameteri(_distance,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTextureParameteri(_distance,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glTextureParameteri(_distance,GL_TEXTURE_WRAP_R,GL_CLAMP_TO_EDGE);
            glCreateRenderbuffers(1,&_depth);
            glNamedRenderbufferStorage(_depth,GL_DEPTH_COMPONENT24,size,size);
            glNamedFramebufferRenderbuffer(_fbo,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,_depth);
            glNamedFramebufferDrawBuffer(_fbo,GL_COLOR_ATTACHMENT0);
            glNamedFramebufferReadBuffer(_fbo,GL_COLOR_ATTACHMENT0);
            for (int face=0; face<6; ++face) {
                glNamedFramebufferTextureLayer(_fbo,GL_COLOR_ATTACHMENT0,_distance,0,face);
                if (glCheckNamedFramebufferStatus(_fbo,GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) {
                    Destroy(); throw std::runtime_error("Failed to create point-light shadow cubemap framebuffer");
                }
            }
        }
        void BindFace(int face) const {
            glNamedFramebufferTextureLayer(_fbo,GL_COLOR_ATTACHMENT0,_distance,0,face);
            glBindFramebuffer(GL_FRAMEBUFFER,_fbo);
        }
        GLuint Texture() const { return _distance; }
        void Destroy() {
            if (_fbo) glDeleteFramebuffers(1,&_fbo);
            if (_depth) glDeleteRenderbuffers(1,&_depth);
            if (_distance) glDeleteTextures(1,&_distance);
            _fbo=_depth=_distance=0;
        }
    private:
        GLuint _fbo{},_depth{},_distance{};
    };
}

namespace Eugenix
{
    class OGLDevPointShadow43App final : public SandboxApp
    {
    protected:
        bool onInit() override {
            _shadowProgram=MakeShaderProgram(PointShadow43::shadowVertex,PointShadow43::shadowFragment);
            _sceneProgram=MakeShaderProgram(PointShadow43::sceneVertex,PointShadow43::sceneFragment);
            _previewProgram=MakeShaderProgram(PointShadow43::previewVertex,PointShadow43::previewFragment);
            createGeometry(); _screenVao.Create(); _shadowCube.Create(shadowSize);
            glfwSetInputMode(WindowHandle(),GLFW_CURSOR,GLFW_CURSOR_NORMAL);
            return true;
        }
        void onUpdate(float dt) override {
            _camera.keyControl(getKeys(),dt); _camera.mouseControl(getMouseButtons(),getXChange(),getYChange());
            if (_animateLight) { _time+=dt; _lightPosition.x=1.8f*std::cos(_time); _lightPosition.z=1.8f*std::sin(_time); }
        }
        void onRender() override {
            using namespace Render;
            const std::array<glm::vec3,6> dirs = {{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}};
            const std::array<glm::vec3,6> ups = {{{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}}};
            const auto lightProjection=glm::perspective(glm::radians(90.0f),1.0f,0.1f,lightFar);
            glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
            OpenGL::Commands::Viewport(0,0,shadowSize,shadowSize);
            _shadowProgram.Bind(); _shadowProgram.SetUniform("lightPosition",_lightPosition); _meshVao.Bind();
            for (int face=0;face<6;++face) {
                _shadowCube.BindFace(face);
                const float farClear[]={lightFar * 4.0f,0,0,0};
                glClearBufferfv(GL_COLOR,0,farClear); glClear(GL_DEPTH_BUFFER_BIT);
                _shadowProgram.SetUniform("lightViewProjection",lightProjection * glm::lookAt(_lightPosition,_lightPosition+dirs[face],ups[face]));
                drawScene(_shadowProgram);
            }
            glBindFramebuffer(GL_FRAMEBUFFER,0); OpenGL::Commands::Viewport(0,0,width(),height());
            glClearColor(0.035f,0.05f,0.075f,1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glBindTextureUnit(0,_shadowCube.Texture());
            if (_viewMode>0) {
                glDisable(GL_DEPTH_TEST); _previewProgram.Bind();
                _previewProgram.SetUniform("shadowMap",0); _previewProgram.SetUniform("face",_viewMode-1);
                _previewProgram.SetUniform("lightFar",lightFar); _screenVao.Bind();
                OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3); glEnable(GL_DEPTH_TEST);
            } else {
                const auto vp=glm::perspective(glm::radians(45.0f),float(width())/float(height()),0.1f,100.0f)*_camera.CalculateViewMatrix();
                _sceneProgram.Bind(); _sceneProgram.SetUniform("viewProjection",vp);
                _sceneProgram.SetUniform("lightPosition",_lightPosition); _sceneProgram.SetUniform("shadowMap",0);
                _sceneProgram.SetUniform("lightFar",lightFar); _sceneProgram.SetUniform("bias",_bias);
                _sceneProgram.SetUniform("shadows",_shadows); _sceneProgram.SetUniform("marker",false);
                _meshVao.Bind(); drawScene(_sceneProgram);
                const auto marker=glm::scale(glm::translate(glm::mat4(1),_lightPosition),glm::vec3(0.1f));
                _sceneProgram.SetUniform("model",marker); _sceneProgram.SetUniform("marker",true);
                OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles,_indexCount,DataType::UInt);
            }
        }
        void onDebugUI() override {
            ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(395,220),ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 43: point light shadows");
            const char* views[]={"Scene","Cubemap +X","Cubemap -X","Cubemap +Y","Cubemap -Y","Cubemap +Z","Cubemap -Z"};
            ImGui::Combo("View",&_viewMode,views,IM_ARRAYSIZE(views));
            ImGui::Checkbox("Shadows",&_shadows); ImGui::Checkbox("Animate light",&_animateLight);
            if (ImGui::SliderFloat3("Light position",&_lightPosition.x,-4.0f,4.0f)) _animateLight=false;
            ImGui::SliderFloat("Distance bias",&_bias,0.0f,0.15f,"%.3f");
            ImGui::TextUnformatted("Cubemap: dark = near; white = far / empty.");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::End();
        }
        void onCleanup() override {
            _shadowCube.Destroy(); _meshVao.Destroy(); _screenVao.Destroy();
            _vertexBuffer.Destroy(); _indexBuffer.Destroy();
            _shadowProgram.Destroy(); _sceneProgram.Destroy(); _previewProgram.Destroy();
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
            drawObject(program,transform({0,-1.15f,0},{5,0.15f,5}),{0.56f,0.61f,0.66f});
            drawObject(program,transform({0,1.2f,-4.8f},{5,2.2f,0.15f}),{0.48f,0.55f,0.63f});
            drawObject(program,transform({-1.9f,-0.15f,-1.1f},{0.6f,0.85f,0.6f},0.3f),{0.84f,0.35f,0.12f});
            drawObject(program,transform({1.8f,-0.35f,-1.3f},{0.6f,0.65f,0.6f},-0.2f),{0.15f,0.48f,0.8f});
            drawObject(program,transform({0.0f,-0.55f,2.3f},{0.45f,0.45f,0.45f},0.4f),{0.35f,0.72f,0.25f});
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

        static constexpr int shadowSize=512;
        static constexpr float lightFar=18.0f;
        Camera _camera{glm::vec3(7,5.5f,11),glm::vec3(0,1,0),-122.0f,-20.0f,4.0f,0.12f};
        PointShadow43::ShadowCube _shadowCube;
        Render::OpenGL::Buffer _vertexBuffer,_indexBuffer;
        Render::OpenGL::VertexArray _meshVao,_screenVao;
        Render::OpenGL::ShaderProgram _shadowProgram,_sceneProgram,_previewProgram;
        uint32_t _indexCount{};
        glm::vec3 _lightPosition{1.8f,2.4f,0};
        float _time{},_bias{0.045f};
        int _viewMode{};
        bool _animateLight{true},_shadows{true};
    };
}

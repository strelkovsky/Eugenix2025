#pragma once

#include <random>
#include "35-DeferredShadingApp.h"

namespace Eugenix::SSAO46
{
    inline constexpr std::string_view geometryVertex = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model, view, projection;
out vec3 viewNormal;
void main() {
    mat4 mv=view*model;
    vec4 p=mv*vec4(position,1.0);
    viewNormal=transpose(inverse(mat3(mv)))*normal;
    gl_Position=projection*p;
}
)glsl";
    inline constexpr std::string_view geometryFragment = R"glsl(
#version 460 core
in vec3 viewNormal;
uniform vec3 tint;
layout(location=0) out vec4 normalOut;
layout(location=1) out vec4 colorOut;
void main() {
    normalOut=vec4(normalize(viewNormal),1.0);
    colorOut=vec4(tint,1.0);
}
)glsl";
    inline constexpr std::string_view screenVertex = R"glsl(
#version 460 core
out vec2 uv;
void main() {
    vec2 p=vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv=p; gl_Position=vec4(p*2.0-1.0,0,1);
}
)glsl";
    inline constexpr std::string_view aoFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D depthMap, normals;
uniform mat4 projection, inverseProjection;
uniform vec3 kernel[32];
uniform float radius, bias;
out float ao;
vec3 reconstructPosition(vec2 coord, float depth) {
    vec4 clip=vec4(coord*2.0-1.0,depth*2.0-1.0,1.0);
    vec4 p=inverseProjection*clip;
    return p.xyz/p.w;
}
void main() {
    float depth=texture(depthMap,uv).r;
    if (depth >= 1.0) { ao=1.0; return; }
    vec3 pos=reconstructPosition(uv,depth);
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
        vec3 samplePosition=pos+tbn*kernel[i]*radius;
        vec4 projected=projection*vec4(samplePosition,1.0);
        if (projected.w<=0.0) continue;
        vec2 sampleUV=projected.xy/projected.w*0.5+0.5;
        if (any(lessThan(sampleUV,vec2(0))) || any(greaterThan(sampleUV,vec2(1)))) continue;
        float neighborDepth=texture(depthMap,sampleUV).r;
        if (neighborDepth>=1.0) continue;
        float neighborZ=reconstructPosition(sampleUV,neighborDepth).z;
        float range=smoothstep(0.0,1.0,radius/max(abs(pos.z-neighborZ),0.0001));
        blocked += (neighborZ >= samplePosition.z + bias ? 1.0 : 0.0)*range;
    }
    ao=clamp(1.0-blocked/32.0,0.0,1.0);
}
)glsl";
    inline constexpr std::string_view blurFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D aoTexture, depthMap, normals;
uniform mat4 inverseProjection;
uniform float radius;
out float ao;
vec3 reconstructPosition(vec2 coord, float depth) {
    vec4 clip=vec4(coord*2.0-1.0,depth*2.0-1.0,1.0);
    vec4 p=inverseProjection*clip;
    return p.xyz/p.w;
}
void main() {
    float depth=texture(depthMap,uv).r;
    if (depth>=1.0) { ao=1.0; return; }
    float centerZ=reconstructPosition(uv,depth).z;
    vec3 n=normalize(texture(normals,uv).xyz);
    vec2 texel=1.0/vec2(textureSize(aoTexture,0));
    float sum=0.0, total=0.0;
    for (int y=-2;y<=2;++y) for (int x=-2;x<=2;++x) {
        vec2 coord=uv+vec2(x,y)*texel;
        if (any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) continue;
        float neighborDepth=texture(depthMap,coord).r;
        if (neighborDepth>=1.0) continue;
        float neighborZ=reconstructPosition(coord,neighborDepth).z;
        vec3 nn=normalize(texture(normals,coord).xyz);
        float weight=exp(-0.25*float(x*x+y*y))*exp(-abs(centerZ-neighborZ)*8.0/max(radius,0.001))*pow(max(dot(n,nn),0.0),8.0);
        sum+=texture(aoTexture,coord).r*weight; total+=weight;
    }
    ao=total>0.0 ? sum/total : 1.0;
}
)glsl";
    inline constexpr std::string_view finalFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D depthMap,normals,albedo,rawAO,blurredAO;
uniform mat4 view,inverseProjection;
uniform int mode;
uniform float intensity,screenWidth;
out vec4 color;
vec3 reconstructPosition(vec2 coord, float depth) {
    vec4 clip=vec4(coord*2.0-1.0,depth*2.0-1.0,1.0);
    vec4 p=inverseProjection*clip;
    return p.xyz/p.w;
}
void main() {
    float depth=texture(depthMap,uv).r;
    if (depth>=1.0) { color=vec4(0.035,0.05,0.075,1); return; }
    vec3 pos=reconstructPosition(uv,depth);
    if (mode==5) { color=vec4(clamp(pos/15.0+0.5,0.0,1.0),1.0); return; }
    if (mode==6) { color=vec4(vec3(clamp(-pos.z/25.0,0.0,1.0)),1.0); return; }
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
    class Targets final
    {
    public:
        Targets()=default;
        Targets(const Targets&)=delete;
        Targets& operator=(const Targets&)=delete;
        void Resize(int width,int height) {
            if (width<=0 || height<=0 || (_geometry && _width==width && _height==height)) return;
            Targets next;
            try { next.create(width,height); } catch (...) { next.Destroy(); throw; }
            std::swap(_geometry,next._geometry); std::swap(_aoFbo,next._aoFbo); std::swap(_blurFbo,next._blurFbo);
            std::swap(_depth,next._depth); std::swap(_normal,next._normal);
            std::swap(_color,next._color); std::swap(_ao,next._ao); std::swap(_blur,next._blur);
            std::swap(_width,next._width); std::swap(_height,next._height); next.Destroy();
        }
        void Geometry() const { glBindFramebuffer(GL_FRAMEBUFFER,_geometry); }
        void AO() const { glBindFramebuffer(GL_FRAMEBUFFER,_aoFbo); }
        void Blur() const { glBindFramebuffer(GL_FRAMEBUFFER,_blurFbo); }
        GLuint Depth() const { return _depth; } GLuint Normal() const { return _normal; }
        GLuint Color() const { return _color; } GLuint Raw() const { return _ao; } GLuint Blurred() const { return _blur; }
        void Destroy() {
            for (auto* fbo : {&_geometry,&_aoFbo,&_blurFbo}) { if (*fbo) glDeleteFramebuffers(1,fbo); *fbo=0; }
            for (auto* texture : {&_depth,&_normal,&_color,&_ao,&_blur}) { if (*texture) glDeleteTextures(1,texture); *texture=0; }
            _width=_height=0;
        }
    private:
        static void texture(GLuint& handle,GLenum format,int width,int height) {
            glCreateTextures(GL_TEXTURE_2D,1,&handle); glTextureStorage2D(handle,1,format,width,height);
            glTextureParameteri(handle,GL_TEXTURE_MIN_FILTER,GL_NEAREST); glTextureParameteri(handle,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTextureParameteri(handle,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glTextureParameteri(handle,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        }
        void create(int width,int height) {
            _width=width; _height=height;
            glCreateFramebuffers(1,&_geometry); glCreateFramebuffers(1,&_aoFbo); glCreateFramebuffers(1,&_blurFbo);
            texture(_depth,GL_DEPTH_COMPONENT24,width,height); texture(_normal,GL_RGBA16F,width,height);
            texture(_color,GL_RGBA8,width,height); texture(_ao,GL_R16F,width,height); texture(_blur,GL_R16F,width,height);
            glNamedFramebufferTexture(_geometry,GL_COLOR_ATTACHMENT0,_normal,0);
            glNamedFramebufferTexture(_geometry,GL_COLOR_ATTACHMENT1,_color,0);
            constexpr GLenum buffers[]={GL_COLOR_ATTACHMENT0,GL_COLOR_ATTACHMENT1};
            glNamedFramebufferDrawBuffers(_geometry,2,buffers);
            glNamedFramebufferTexture(_geometry,GL_DEPTH_ATTACHMENT,_depth,0);
            glNamedFramebufferTexture(_aoFbo,GL_COLOR_ATTACHMENT0,_ao,0); glNamedFramebufferDrawBuffer(_aoFbo,GL_COLOR_ATTACHMENT0);
            glNamedFramebufferTexture(_blurFbo,GL_COLOR_ATTACHMENT0,_blur,0); glNamedFramebufferDrawBuffer(_blurFbo,GL_COLOR_ATTACHMENT0);
            for (auto fbo : {_geometry,_aoFbo,_blurFbo})
                if (glCheckNamedFramebufferStatus(fbo,GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
                    throw std::runtime_error("Failed to create SSAO framebuffers");
        }
        GLuint _geometry{},_aoFbo{},_blurFbo{},_depth{},_normal{},_color{},_ao{},_blur{};
        int _width{},_height{};
    };
}

namespace Eugenix
{
    class OGLDevSSAO46App final : public SandboxApp
    {
    protected:
        bool onInit() override {
            _geometry=MakeShaderProgram(SSAO46::geometryVertex,SSAO46::geometryFragment);
            _ao=MakeShaderProgram(SSAO46::screenVertex,SSAO46::aoFragment);
            _blur=MakeShaderProgram(SSAO46::screenVertex,SSAO46::blurFragment);
            _final=MakeShaderProgram(SSAO46::screenVertex,SSAO46::finalFragment);
            createGeometry(); createKernel(); _screenVao.Create(); _targets.Resize(width(),height());
            glfwSetInputMode(WindowHandle(),GLFW_CURSOR,GLFW_CURSOR_NORMAL); return true;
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
            const auto inverseProjection=glm::inverse(projection);
            OpenGL::Commands::Viewport(0,0,width(),height());
            _targets.Geometry(); glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
            glClearColor(0,0,0,0); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            _geometry.Bind(); _geometry.SetUniform("view",view); _geometry.SetUniform("projection",projection);
            _meshVao.Bind(); drawScene();
            glDisable(GL_DEPTH_TEST); _screenVao.Bind();
            glBindTextureUnit(0,_targets.Depth()); glBindTextureUnit(1,_targets.Normal());
            _targets.AO(); _ao.Bind(); _ao.SetUniform("depthMap",0); _ao.SetUniform("normals",1);
            _ao.SetUniform("projection",projection); _ao.SetUniform("inverseProjection",inverseProjection); _ao.SetUniform("radius",_radius); _ao.SetUniform("bias",_bias);
            for (size_t i=0;i<_kernel.size();++i) _ao.SetUniform("kernel["+std::to_string(i)+"]",_kernel[i]);
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3);
            _targets.Blur(); _blur.Bind(); _blur.SetUniform("depthMap",0); _blur.SetUniform("normals",1); _blur.SetUniform("inverseProjection",inverseProjection);
            glBindTextureUnit(2,_targets.Raw()); _blur.SetUniform("aoTexture",2); _blur.SetUniform("radius",_radius);
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3);
            glBindFramebuffer(GL_FRAMEBUFFER,0); _final.Bind();
            glBindTextureUnit(2,_targets.Color()); glBindTextureUnit(3,_targets.Raw()); glBindTextureUnit(4,_targets.Blurred());
            _final.SetUniform("depthMap",0); _final.SetUniform("normals",1); _final.SetUniform("albedo",2);
            _final.SetUniform("rawAO",3); _final.SetUniform("blurredAO",4); _final.SetUniform("view",view); _final.SetUniform("inverseProjection",inverseProjection);
            _final.SetUniform("mode",_mode); _final.SetUniform("intensity",_intensity); _final.SetUniform("screenWidth",float(width()));
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3); glEnable(GL_DEPTH_TEST);
        }
        void onDebugUI() override {
            ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390,210),ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 46: SSAO depth reconstruction");
            const char* views[]={"SSAO on","SSAO off","Raw AO","Blurred AO","Split: off | on","Reconstructed position","Linear view depth"};
            ImGui::Combo("View",&_mode,views,IM_ARRAYSIZE(views));
            ImGui::SliderFloat("Radius",&_radius,0.1f,2.0f);
            ImGui::SliderFloat("Bias",&_bias,0.0f,0.15f);
            ImGui::SliderFloat("Intensity",&_intensity,0.0f,1.0f);
            ImGui::Checkbox("Animate object",&_animate);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look"); ImGui::End();
        }
        void onCleanup() override {
            _targets.Destroy(); _meshVao.Destroy(); _screenVao.Destroy(); _vertexBuffer.Destroy(); _indexBuffer.Destroy();
            _geometry.Destroy(); _ao.Destroy(); _blur.Destroy(); _final.Destroy();
        }
    private:
        void createKernel() {
            std::mt19937 rng(45); std::uniform_real_distribution<float> dist(0.0f,1.0f);
            for (size_t i=0;i<_kernel.size();++i) {
                glm::vec3 sample(dist(rng)*2.0f-1.0f,dist(rng)*2.0f-1.0f,dist(rng));
                sample=glm::normalize(sample)*dist(rng);
                float scale=float(i)/float(_kernel.size()-1);
                _kernel[i]=sample*(0.1f+0.9f*scale*scale);
            }
        }
        void drawObject(const glm::vec3& position,const glm::vec3& scale,float angle,const glm::vec3& tint) {
            auto m=glm::translate(glm::mat4(1),position); m=glm::rotate(m,angle,glm::vec3(0,1,0)); m=glm::scale(m,scale);
            _geometry.SetUniform("model",m); _geometry.SetUniform("tint",tint);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles,_indexCount,Render::DataType::UInt);
        }
        void drawScene() {
            drawObject({0,-1.15f,0},{5,0.15f,5},0,{0.64f,0.67f,0.70f});
            drawObject({0,1.2f,-4.8f},{5,2.2f,0.15f},0,{0.48f,0.53f,0.61f});
            drawObject({-4.8f,1.2f,0},{0.15f,2.2f,5},0,{0.46f,0.52f,0.58f});
            drawObject({-1.3f,-0.25f,-1.0f},{0.7f,0.75f,0.7f},_time*0.4f,{0.85f,0.43f,0.17f});
            drawObject({1.2f,-0.45f,0.2f},{0.55f,0.55f,0.55f},0.3f,{0.20f,0.53f,0.82f});
            drawObject({0.0f,-0.7f,1.8f},{0.3f,0.3f,0.3f},0.2f,{0.40f,0.75f,0.30f});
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

        Camera _camera{glm::vec3(6,5,9),glm::vec3(0,1,0),-123.0f,-24.0f,4.0f,0.12f};
        SSAO46::Targets _targets;
        Render::OpenGL::Buffer _vertexBuffer,_indexBuffer;
        Render::OpenGL::VertexArray _meshVao,_screenVao;
        Render::OpenGL::ShaderProgram _geometry,_ao,_blur,_final;
        std::array<glm::vec3,32> _kernel{};
        uint32_t _indexCount{};
        float _time{},_radius{0.8f},_bias{0.025f},_intensity{1.0f};
        int _mode{4};
        bool _animate{true},_resizePending{};
    };
}

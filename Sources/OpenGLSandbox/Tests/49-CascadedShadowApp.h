#pragma once

#include <limits>
#include "42-ShadowPCFApp.h"

namespace Eugenix::CascadedShadow49
{
    inline constexpr std::string_view sceneVertex=R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model, view, projection;
out vec3 worldPos, worldNormal;
out float viewDepth;
void main() {
    vec4 world=model*vec4(position,1.0);
    worldPos=world.xyz;
    worldNormal=transpose(inverse(mat3(model)))*normal;
    vec4 vp=view*world;
    viewDepth=-vp.z;
    gl_Position=projection*vp;
}
)glsl";
    inline constexpr std::string_view sceneFragment=R"glsl(
#version 460 core
in vec3 worldPos, worldNormal;
in float viewDepth;
uniform mat4 lightVP[4];
uniform sampler2DShadow shadow0,shadow1,shadow2,shadowSingle;
uniform vec3 lightDirection,tint;
uniform vec2 splitDistances;
uniform float farDistance,bias;
uniform bool pcf, singleMap, showCascades;
out vec4 color;
float compareMap(int i,vec3 p) {
    if (i==0) return texture(shadow0,p);
    if (i==1) return texture(shadow1,p);
    if (i==2) return texture(shadow2,p);
    return texture(shadowSingle,p);
}
float visibility(int i,vec3 n) {
    vec4 clip=lightVP[i]*vec4(worldPos,1);
    vec3 p=clip.xyz/clip.w*0.5+0.5;
    if (any(lessThan(p,vec3(0))) || any(greaterThan(p,vec3(1)))) return 1.0;
    p.z-=bias*(1.0+1.5*(1.0-max(dot(n,lightDirection),0.0)));
    if (!pcf) return compareMap(i,p);
    // All four maps have identical dimensions.
    vec2 texel=1.0/vec2(textureSize(shadow0,0));
    float sum=0.0;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x)
        sum+=compareMap(i,vec3(p.xy+vec2(x,y)*texel,p.z));
    return sum/9.0;
}
void main() {
    int cascade=viewDepth<=splitDistances.x ? 0 : (viewDepth<=splitDistances.y ? 1 : 2);
    vec3 n=normalize(worldNormal);
    float lit=viewDepth>farDistance ? 1.0 : visibility(singleMap ? 3 : cascade,n);
    float diffuse=max(dot(n,lightDirection),0.0);
    vec3 base=tint;
    if (showCascades && viewDepth<=farDistance) {
        vec3 bands[3]=vec3[3](vec3(1,0.2,0.2),vec3(0.2,1,0.25),vec3(0.2,0.4,1));
        base=mix(base,bands[cascade],0.5);
    }
    color=vec4(base*(0.2+0.8*diffuse*lit),1);
}
)glsl";
    inline constexpr std::string_view previewVertex=R"glsl(
#version 460 core
out vec2 uv;
void main() { vec2 p=vec2((gl_VertexID << 1)&2,gl_VertexID&2); uv=p; gl_Position=vec4(p*2.0-1.0,0,1); }
)glsl";
    inline constexpr std::string_view previewFragment=R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D depthMap;
out vec4 color;
void main() { float d=texture(depthMap,uv).r; color=vec4(vec3(d),1); }
)glsl";
}

namespace Eugenix
{
    class OGLDevCascadedShadow49App final : public SandboxApp
    {
    protected:
        bool onInit() override {
            _depthProgram=MakeShaderProgram(PCF42::depthVertex,PCF42::depthFragment);
            _sceneProgram=MakeShaderProgram(CascadedShadow49::sceneVertex,CascadedShadow49::sceneFragment);
            _previewProgram=MakeShaderProgram(CascadedShadow49::previewVertex,CascadedShadow49::previewFragment);
            _previewProgram.SetUniform("depthMap",4);
            createGeometry(); _screenVao.Create();
            for(auto& shadow:_shadows) shadow.Create(shadowSize);
            glCreateSamplers(1,&_rawSampler); glSamplerParameteri(_rawSampler,GL_TEXTURE_COMPARE_MODE,GL_NONE);
            glSamplerParameteri(_rawSampler,GL_TEXTURE_MIN_FILTER,GL_NEAREST); glSamplerParameteri(_rawSampler,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glSamplerParameteri(_rawSampler,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE); glSamplerParameteri(_rawSampler,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glfwSetInputMode(WindowHandle(),GLFW_CURSOR,GLFW_CURSOR_NORMAL); return true;
        }
        void onUpdate(float dt) override {
            _camera.keyControl(getKeys(),dt); _camera.mouseControl(getMouseButtons(),getXChange(),getYChange());
            if (_animate) _angle+=dt*0.5f;
        }
        void onRender() override {
            using namespace Render;
            const float aspect=float(width())/float(height());
            const auto view=_camera.CalculateViewMatrix();
            const auto projection=glm::perspective(glm::radians(fov),aspect,nearPlane,farPlane);
            const glm::vec3 toLight=glm::normalize(glm::vec3(-3,7,4));
            const auto lightView=glm::lookAt(toLight*100.0f,glm::vec3(0),glm::vec3(0,1,0));
            const std::array<float,4> ends={nearPlane,_splitNear,_splitMiddle,farPlane};
            for (size_t i=0;i<3;++i) _lightVP[i]=fitCascade(view,lightView,aspect,ends[i],ends[i+1]);
            _lightVP[3]=fitCascade(view,lightView,aspect,nearPlane,farPlane);
            glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
            OpenGL::Commands::Viewport(0,0,shadowSize,shadowSize);
            _depthProgram.Bind(); _meshVao.Bind();
            for (size_t i=0;i<_shadows.size();++i) {
                _shadows[i].Bind(); glClear(GL_DEPTH_BUFFER_BIT);
                _depthProgram.SetUniform("lightViewProjection",_lightVP[i]); drawScene(_depthProgram);
            }
            glBindFramebuffer(GL_FRAMEBUFFER,0); OpenGL::Commands::Viewport(0,0,width(),height());
            glClearColor(0.045f,0.065f,0.095f,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            for (int i=0;i<4;++i) glBindTextureUnit(i,_shadows[i].Texture());
            if (_viewMode>=3) {
                glDisable(GL_DEPTH_TEST); glBindTextureUnit(4,_shadows[_viewMode-3].Texture()); glBindSampler(4,_rawSampler);
                _previewProgram.Bind(); _screenVao.Bind(); OpenGL::Commands::DrawVertices(PrimitiveType::Triangles,3);
                glEnable(GL_DEPTH_TEST);
            } else {
                _sceneProgram.Bind(); _sceneProgram.SetUniform("view",view); _sceneProgram.SetUniform("projection",projection);
                _sceneProgram.SetUniform("shadow0",0); _sceneProgram.SetUniform("shadow1",1);
                _sceneProgram.SetUniform("shadow2",2); _sceneProgram.SetUniform("shadowSingle",3);
                for(int i=0;i<4;++i) _sceneProgram.SetUniform("lightVP["+std::to_string(i)+"]",_lightVP[i]);
                _sceneProgram.SetUniform("lightDirection",toLight); _sceneProgram.SetUniform("splitDistances",glm::vec2(_splitNear,_splitMiddle));
                _sceneProgram.SetUniform("farDistance",farPlane); _sceneProgram.SetUniform("bias",_bias);
                _sceneProgram.SetUniform("pcf",_pcf); _sceneProgram.SetUniform("singleMap",_viewMode==1);
                _sceneProgram.SetUniform("showCascades",_viewMode==2); _meshVao.Bind(); drawScene(_sceneProgram);
            }
        }
        void onDebugUI() override {
            ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(415,240),ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 49: cascaded shadows");
            const char* modes[]={"Cascades","Single map","Cascade colors","Near depth","Middle depth","Far depth","Single depth"};
            ImGui::Combo("View",&_viewMode,modes,IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("Near split",&_splitNear,5.0f,15.0f,"%.1f");
            ImGui::SliderFloat("Middle split",&_splitMiddle,16.0f,35.0f,"%.1f");
            ImGui::SliderFloat("Depth bias",&_bias,0.0f,0.01f,"%.4f");
            ImGui::Checkbox("PCF 3x3",&_pcf); ImGui::SameLine(); ImGui::Checkbox("Animate object",&_animate);
            ImGui::Text("Ranges: %.1f / %.1f / %.1f",_splitNear,_splitMiddle,farPlane);
            ImGui::TextUnformatted("Cascade colors: near red, middle green, far blue.");
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look"); ImGui::End();
        }
        void onCleanup() override {
            glUseProgram(0); glBindSampler(4,0); glBindTextureUnit(4,0);
            if (_rawSampler) glDeleteSamplers(1,&_rawSampler); _rawSampler=0;
            for(auto& shadow:_shadows) shadow.Destroy();
            _meshVao.Destroy(); _screenVao.Destroy(); _vertexBuffer.Destroy(); _indexBuffer.Destroy();
            _depthProgram.Destroy(); _sceneProgram.Destroy(); _previewProgram.Destroy();
        }
    private:
        glm::mat4 fitCascade(const glm::mat4& view,const glm::mat4& lightView,float aspect,float splitNear,float splitFar) const {
            const auto sliceProjection=glm::perspective(glm::radians(fov),aspect,splitNear,splitFar);
            const auto inverseViewProjection=glm::inverse(sliceProjection*view);
            glm::vec3 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
            for(int z=-1;z<=1;z+=2) for(int y=-1;y<=1;y+=2) for(int x=-1;x<=1;x+=2) {
                glm::vec4 corner=inverseViewProjection*glm::vec4(float(x),float(y),float(z),1.0f);
                corner/=corner.w;
                const glm::vec3 p=glm::vec3(lightView*corner);
                lo=glm::min(lo,p); hi=glm::max(hi,p);
            }
            // XY padding prevents edge clipping; Z padding includes nearby off-frustum casters.
            const glm::vec2 pad=(glm::vec2(hi)-glm::vec2(lo))*0.03f+glm::vec2(0.05f);
            constexpr float casterPadding=30.0f;
            return glm::ortho(lo.x-pad.x,hi.x+pad.x,lo.y-pad.y,hi.y+pad.y,-hi.z-casterPadding,-lo.z+casterPadding)*lightView;
        }
        void drawObject(Render::OpenGL::ShaderProgram& program,const glm::vec3& position,const glm::vec3& scale,float angle,const glm::vec3& tint) {
            auto m=glm::translate(glm::mat4(1),position); m=glm::rotate(m,angle,glm::vec3(0,1,0)); m=glm::scale(m,scale);
            program.SetUniform("model",m); program.SetUniform("tint",tint);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles,_indexCount,Render::DataType::UInt);
        }
        void drawScene(Render::OpenGL::ShaderProgram& program) {
            drawObject(program,{0,-1.15f,-18},{10,0.15f,37},0,{0.57f,0.62f,0.68f});
            drawObject(program,{-2.0f,-0.05f,6},{0.6f,0.95f,0.6f},_angle,{0.9f,0.38f,0.16f});
            drawObject(program,{2.0f,-0.2f,1},{0.65f,0.8f,0.65f},0.3f,{0.25f,0.57f,0.87f});
            drawObject(program,{-2.0f,-0.1f,-6},{0.7f,0.9f,0.7f},0.2f,{0.38f,0.78f,0.25f});
            drawObject(program,{2.0f,-0.15f,-15},{0.7f,0.85f,0.7f},0.6f,{0.85f,0.47f,0.18f});
            drawObject(program,{-2.0f,0.0f,-26},{0.9f,1.0f,0.9f},0.2f,{0.28f,0.62f,0.85f});
            drawObject(program,{2.0f,0.2f,-38},{1.0f,1.2f,1.0f},0.4f,{0.62f,0.4f,0.82f});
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
        static constexpr float fov=45.0f,nearPlane=0.1f,farPlane=55.0f;
        Camera _camera{glm::vec3(0,5.5f,14),glm::vec3(0,1,0),-90.0f,-16.0f,5.0f,0.12f};
        std::array<PCF42::ShadowMap,4> _shadows;
        std::array<glm::mat4,4> _lightVP{};
        Render::OpenGL::Buffer _vertexBuffer,_indexBuffer;
        Render::OpenGL::VertexArray _meshVao,_screenVao;
        Render::OpenGL::ShaderProgram _depthProgram,_sceneProgram,_previewProgram;
        GLuint _rawSampler{};
        uint32_t _indexCount{};
        float _angle{},_splitNear{10.0f},_splitMiddle{24.0f},_bias{0.0015f};
        int _viewMode{};
        bool _pcf{false},_animate{true};
    };
}


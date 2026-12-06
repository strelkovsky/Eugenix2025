#pragma once

#include "35-DeferredShadingApp.h"

namespace Eugenix::PCF42
{
    inline constexpr std::string_view depthVertex = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
uniform mat4 model, lightViewProjection;
void main() { gl_Position = lightViewProjection * model * vec4(position,1.0); }
)glsl";
    inline constexpr std::string_view depthFragment = R"glsl(
#version 460 core
void main() { }
)glsl";
    inline constexpr std::string_view sceneVertex = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model, viewProjection, lightViewProjection;
out vec3 worldPos, worldNormal;
out vec4 lightClip;
void main() {
    vec4 world = model * vec4(position,1.0);
    worldPos = world.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    lightClip = lightViewProjection * world;
    gl_Position = viewProjection * world;
}
)glsl";
    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec3 worldPos, worldNormal;
in vec4 lightClip;
uniform sampler2DShadow shadowMap;
uniform vec3 lightDirection, tint;
uniform float bias, radius;
uniform int mode;
uniform float screenWidth;
out vec4 color;
float visibility(vec3 n, bool pcf) {
    vec3 coords = lightClip.xyz / lightClip.w * 0.5 + 0.5;
    if (coords.z <= 0.0 || coords.z >= 1.0 || any(lessThan(coords.xy,vec2(0.0))) || any(greaterThan(coords.xy,vec2(1.0)))) return 1.0;
    float slopeBias = bias * (1.0 + 1.5 * (1.0 - max(dot(n, lightDirection), 0.0)));
    float reference = coords.z - slopeBias;
    if (!pcf) return texture(shadowMap,vec3(coords.xy,reference));
    vec2 texel = 1.0 / vec2(textureSize(shadowMap,0));
    float sum = 0.0;
    for (int y=-1; y<=1; ++y) for (int x=-1; x<=1; ++x)
        sum += texture(shadowMap,vec3(coords.xy + vec2(x,y)*texel*radius,reference));
    return sum / 9.0;
}
void main() {
    vec3 n = normalize(worldNormal);
    bool pcf = mode == 2 || (mode == 0 && gl_FragCoord.x >= screenWidth * 0.5);
    float lit = visibility(n,pcf);
    float diffuse = max(dot(n, lightDirection),0.0);
    vec3 result = tint * (0.18 + 0.82 * diffuse * lit);
    if (mode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(result,1.0);
}
)glsl";
    class ShadowMap final
    {
    public:
        ShadowMap() = default;
        ShadowMap(const ShadowMap&) = delete;
        ShadowMap& operator=(const ShadowMap&) = delete;
        void Create(int size) {
            glCreateFramebuffers(1,&_fbo);
            glCreateTextures(GL_TEXTURE_2D,1,&_depth);
            glTextureStorage2D(_depth,1,GL_DEPTH_COMPONENT24,size,size);
            // NEAREST keeps each of the nine comparison results discrete.
            glTextureParameteri(_depth,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTextureParameteri(_depth,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTextureParameteri(_depth,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
            glTextureParameteri(_depth,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
            glTextureParameteri(_depth,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);
            glTextureParameteri(_depth,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
            constexpr float border[] = {1,1,1,1}; glTextureParameterfv(_depth,GL_TEXTURE_BORDER_COLOR,border);
            glNamedFramebufferTexture(_fbo,GL_DEPTH_ATTACHMENT,_depth,0);
            glNamedFramebufferDrawBuffer(_fbo,GL_NONE); glNamedFramebufferReadBuffer(_fbo,GL_NONE);
            if (glCheckNamedFramebufferStatus(_fbo,GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) {
                Destroy(); throw std::runtime_error("Failed to create shadow map framebuffer");
            }
        }
        void Bind() const { glBindFramebuffer(GL_FRAMEBUFFER,_fbo); }
        GLuint Texture() const { return _depth; }
        void Destroy() {
            if (_fbo) glDeleteFramebuffers(1,&_fbo);
            if (_depth) glDeleteTextures(1,&_depth);
            _fbo=_depth=0;
        }
    private:
        GLuint _fbo{},_depth{};
    };
}

namespace Eugenix
{
    class OGLDevPCF42App final : public SandboxApp
    {
    protected:
        bool onInit() override {
            _depthProgram = MakeShaderProgram(PCF42::depthVertex,PCF42::depthFragment);
            _sceneProgram = MakeShaderProgram(PCF42::sceneVertex,PCF42::sceneFragment);
            createGeometry(); _shadowMap.Create(shadowSize);
            glfwSetInputMode(WindowHandle(),GLFW_CURSOR,GLFW_CURSOR_NORMAL);
            return true;
        }
        void onUpdate(float dt) override {
            _camera.keyControl(getKeys(),dt); _camera.mouseControl(getMouseButtons(),getXChange(),getYChange());
            if (_animate) _time += dt;
        }
        void onRender() override {
            using namespace Render;
            const glm::vec3 toLight = glm::normalize(glm::vec3(-3.0f,7.0f,4.0f));
            const auto lightViewProjection = glm::ortho(-6.5f,6.5f,-6.5f,6.5f,0.1f,25.0f)
                * glm::lookAt(toLight * 12.0f,glm::vec3(0,0,0),glm::vec3(0,1,0));
            const auto viewProjection = glm::perspective(glm::radians(45.0f),float(width())/float(height()),0.1f,100.0f) * _camera.CalculateViewMatrix();
            glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
            _shadowMap.Bind(); OpenGL::Commands::Viewport(0,0,shadowSize,shadowSize);
            glClear(GL_DEPTH_BUFFER_BIT); _depthProgram.Bind(); _depthProgram.SetUniform("lightViewProjection",lightViewProjection);
            _meshVao.Bind(); drawScene(_depthProgram);
            glBindFramebuffer(GL_FRAMEBUFFER,0); OpenGL::Commands::Viewport(0,0,width(),height());
            glClearColor(0.045f,0.065f,0.095f,1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _sceneProgram.Bind(); _sceneProgram.SetUniform("viewProjection",viewProjection);
            _sceneProgram.SetUniform("lightViewProjection",lightViewProjection); _sceneProgram.SetUniform("lightDirection",toLight);
            _sceneProgram.SetUniform("shadowMap",0); _sceneProgram.SetUniform("screenWidth",float(width()));
            _sceneProgram.SetUniform("mode",_mode); _sceneProgram.SetUniform("bias",_bias); _sceneProgram.SetUniform("radius",_radius);
            glBindTextureUnit(0,_shadowMap.Texture()); _meshVao.Bind(); drawScene(_sceneProgram);
        }
        void onDebugUI() override {
            ImGui::SetNextWindowPos(ImVec2(12,12),ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(360,190),ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 42: shadow PCF");
            const char* modes[] = {"Split: hard | PCF", "Hard shadow", "PCF 3x3"};
            ImGui::Combo("View",&_mode,modes,IM_ARRAYSIZE(modes));
            ImGui::SliderFloat("PCF radius (texels)",&_radius,0.0f,4.0f);
            ImGui::SliderFloat("Depth bias",&_bias,0.0f,0.01f,"%.4f");
            ImGui::Checkbox("Animate object",&_animate);
            ImGui::TextUnformatted("WASD/Q,E: move; RMB: look");
            ImGui::End();
        }
        void onCleanup() override {
            _shadowMap.Destroy(); _meshVao.Destroy(); _vertexBuffer.Destroy(); _indexBuffer.Destroy();
            _depthProgram.Destroy(); _sceneProgram.Destroy();
        }
    private:
        void drawObject(Render::OpenGL::ShaderProgram& program,const glm::mat4& model,const glm::vec3& color) {
            program.SetUniform("model",model); program.SetUniform("tint",color);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles,_indexCount,Render::DataType::UInt);
        }
        void drawScene(Render::OpenGL::ShaderProgram& program) {
            const auto transform = [](glm::vec3 position,glm::vec3 scale,float angle) {
                auto m=glm::translate(glm::mat4(1),position); m=glm::rotate(m,angle,glm::vec3(0,1,0)); return glm::scale(m,scale);
            };
            drawObject(program,transform({0,-1.15f,0},{5.0f,0.15f,5.0f},0),{0.56f,0.61f,0.68f});
            drawObject(program,transform({-0.8f,0.1f,0},{0.7f,1.1f,0.7f},_time*0.5f),{0.82f,0.38f,0.15f});
            drawObject(program,transform({1.6f,-0.45f,-1.5f},{0.48f,0.55f,0.48f},0.35f),{0.16f,0.50f,0.78f});
            drawObject(program,transform({0.8f,-0.65f,1.8f},{0.32f,0.35f,0.32f},0.1f),{0.44f,0.72f,0.32f});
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

        static constexpr int shadowSize = 256;
        Camera _camera{glm::vec3(5,5,9),glm::vec3(0,1,0),-119.0f,-25.0f,4.0f,0.12f};
        PCF42::ShadowMap _shadowMap;
        Render::OpenGL::Buffer _vertexBuffer,_indexBuffer;
        Render::OpenGL::VertexArray _meshVao;
        Render::OpenGL::ShaderProgram _depthProgram,_sceneProgram;
        uint32_t _indexCount{};
        float _time{},_bias{0.0040f},_radius{1.0f};
        int _mode{};
        bool _animate{true};
    };
}

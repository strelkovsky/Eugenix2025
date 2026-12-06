#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <vector>

#include <imgui.h>
#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "Assets/Image.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/GBuffer.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::Deferred35
{
    struct Vertex { glm::vec3 position; glm::vec3 normal; glm::vec2 uv; };

    inline constexpr std::string_view geometryVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
uniform mat4 world;
uniform mat4 viewProjection;
out vec3 worldPosition;
out vec3 worldNormal;
out vec2 texCoord;
void main() {
    vec4 p = world * vec4(position, 1.0);
    worldPosition = p.xyz;
    worldNormal = transpose(inverse(mat3(world))) * normal;
    texCoord = uv;
    gl_Position = viewProjection * p;
}
)glsl";

    // One geometry pass writes all four attributes using MRT.
    inline constexpr std::string_view geometryFragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
in vec2 texCoord;
uniform sampler2D albedoTexture;
uniform vec3 tint;
layout(location = 0) out vec4 outPosition;
layout(location = 1) out vec4 outAlbedo;
layout(location = 2) out vec4 outNormal;
layout(location = 3) out vec2 outUV;
void main() {
    outPosition = vec4(worldPosition, 1.0);
    outAlbedo = vec4(texture(albedoTexture, texCoord).rgb * tint, 1.0);
    outNormal = vec4(normalize(worldNormal), 1.0);
    outUV = texCoord;
}
)glsl";

    inline constexpr std::string_view displayVertex = R"glsl(
#version 460 core
out vec2 uv;
void main() {
    vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline constexpr std::string_view displayFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D positions;
uniform sampler2D albedo;
uniform sampler2D normals;
uniform sampler2D texCoords;
uniform int viewMode;
out vec4 color;

vec3 visualize(int channel, vec2 screenUV) {
    vec4 p = texture(positions, screenUV);
    if (p.a < 0.5) return vec3(0.055, 0.07, 0.10);
    if (channel == 1) return clamp(p.xyz / 10.0 + 0.5, 0.0, 1.0);
    if (channel == 2) return texture(albedo, screenUV).rgb;
    if (channel == 3) return texture(normals, screenUV).xyz * 0.5 + 0.5;
    return vec3(texture(texCoords, screenUV).rg, 0.0);
}
void main() {
    int channel = viewMode;
    vec2 sampleUV = uv;
    if (viewMode == 0) {
        bool right = uv.x >= 0.5;
        bool top = uv.y >= 0.5;
        channel = top ? (right ? 2 : 1) : (right ? 4 : 3);
        sampleUV = fract(uv * 2.0);
    }
    color = vec4(visualize(channel, sampleUV), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevDeferred35App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _geometryProgram = MakeShaderProgram(Deferred35::geometryVertex, Deferred35::geometryFragment);
            _displayProgram = MakeShaderProgram(Deferred35::displayVertex, Deferred35::displayFragment);
            createGeometry();
            createCheckerTexture();
            _screenVao.Create();
            _gBuffer.Resize(width(), height());
            glEnable(GL_DEPTH_TEST);
            glDisable(GL_CULL_FACE);
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_rotate) _angle += deltaTime * 0.45f;
        }

        // Defer allocation and error handling until the render loop, outside
        // the GLFW callback.
        void onResize() override { _resizePending = true; }

        void onRender() override
        {
            using namespace Render;
            if (_resizePending)
            {
                _gBuffer.Resize(width(), height());
                _resizePending = false;
            }
            const auto viewProjection = glm::perspective(glm::radians(45.0f),
                float(width()) / float(height()), 0.1f, 100.0f) * _camera.CalculateViewMatrix();

            _gBuffer.BindForGeometry();
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            _geometryProgram.Bind();
            _geometryProgram.SetUniform("viewProjection", viewProjection);
            _geometryProgram.SetUniform("albedoTexture", 0);
            _checkerTexture.Bind(0);
            _meshVao.Bind();

            drawCube(glm::vec3(0, -1.35f, 0), glm::vec3(4.0f, 0.12f, 3.2f), 0.0f, glm::vec3(0.52f, 0.65f, 0.47f));
            drawCube(glm::vec3(-1.3f, -0.2f, 0), glm::vec3(0.85f), _angle, glm::vec3(0.35f, 0.65f, 0.90f));
            drawCube(glm::vec3(1.25f, -0.4f, -1.0f), glm::vec3(0.65f, 1.0f, 0.65f), -_angle * 0.7f, glm::vec3(0.95f, 0.52f, 0.25f));
            drawCube(glm::vec3(0.3f, -0.65f, 1.3f), glm::vec3(0.55f), _angle * 0.5f, glm::vec3(0.72f, 0.40f, 0.78f));

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDisable(GL_DEPTH_TEST);
            glClearColor(0.055f, 0.07f, 0.10f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            _displayProgram.Bind();
            _displayProgram.SetUniform("positions", 0);
            _displayProgram.SetUniform("albedo", 1);
            _displayProgram.SetUniform("normals", 2);
            _displayProgram.SetUniform("texCoords", 3);
            _displayProgram.SetUniform("viewMode", _viewMode);
            for (int i = 0; i < static_cast<int>(OpenGL::GBuffer::Count); ++i)
                glBindTextureUnit(i, _gBuffer.Texture(static_cast<OpenGL::GBuffer::Channel>(i)));
            _screenVao.Bind();
            OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
            glEnable(GL_DEPTH_TEST);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390, 180), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev 35: G-buffer");
            const char* views[] = {"All four", "World position", "Albedo", "World normal", "UV"};
            ImGui::SetNextItemWidth(160);
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            ImGui::Checkbox("Rotate cubes", &_rotate);
            ImGui::TextUnformatted("Top: position | albedo");
            ImGui::TextUnformatted("Bottom: normal | UV");
            ImGui::TextUnformatted("1-5: select view; WASD/Q,E: move; RMB: look.");
            ImGui::End();
        }

        void onKeyHandle(int key, int, int action, int) override
        {
            if (action == GLFW_PRESS && key >= GLFW_KEY_1 && key <= GLFW_KEY_5)
                _viewMode = key - GLFW_KEY_1;
        }

        void onCleanup() override
        {
            _gBuffer.Destroy(); _meshVao.Destroy(); _screenVao.Destroy();
            _vertexBuffer.Destroy(); _indexBuffer.Destroy(); _checkerTexture.Destroy();
            _geometryProgram.Destroy(); _displayProgram.Destroy();
        }

    private:
        void drawCube(const glm::vec3& position, const glm::vec3& scale, float angle, const glm::vec3& tint)
        {
            auto world = glm::translate(glm::mat4(1.0f), position);
            world = glm::rotate(world, angle, glm::vec3(0, 1, 0));
            world = glm::scale(world, scale);
            _geometryProgram.SetUniform("world", world);
            _geometryProgram.SetUniform("tint", tint);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, _indexCount, Render::DataType::UInt);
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

        void createCheckerTexture()
        {
            constexpr int size = 64;
            auto image = Assets::MakeEmptyImage(size, size, 4);
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x)
                {
                    const uint8_t c = ((x / 8 + y / 8) % 2) ? 215 : 105;
                    auto* pixel = image.pixels.get() + (y * size + x) * 4;
                    pixel[0] = pixel[1] = pixel[2] = c;
                    pixel[3] = 255;
                }
            _checkerTexture.Create();
            _checkerTexture.Upload(image, {.colorSpace = Render::TextureColorSpace::Linear, .mipLevels = 1, .generateMipmaps = false});
            glTextureParameteri(_checkerTexture.NativeHandle(), GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTextureParameteri(_checkerTexture.NativeHandle(), GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        }

        Camera _camera{glm::vec3(0, 3.5f, 9.0f), glm::vec3(0, 1, 0), -90.0f, -20.0f, 4.0f, 0.12f};
        Render::OpenGL::GBuffer _gBuffer;
        Render::OpenGL::Buffer _vertexBuffer, _indexBuffer;
        Render::OpenGL::VertexArray _meshVao, _screenVao;
        Render::OpenGL::Texture2D _checkerTexture;
        Render::OpenGL::ShaderProgram _geometryProgram, _displayProgram;
        uint32_t _indexCount{};
        float _angle{0.35f};
        int _viewMode{};
        bool _rotate{true}, _resizePending{};
    };
}

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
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
#include "39-SilhouetteApp.h"
#include "43-PointShadowApp.h"
#include "TestUtils.h"

namespace Eugenix::LearnPointShadows
{
    inline constexpr std::string_view depthVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
uniform mat4 model;

void main()
{
    // The geometry shader transforms this world-space position per cubemap face.
    gl_Position = model * vec4(position, 1.0);
}
)glsl";

    inline constexpr std::string_view depthGeometry = R"glsl(
#version 460 core
layout(triangles) in;
layout(triangle_strip, max_vertices = 18) out;
uniform mat4 shadowMatrices[6];
out vec3 fragmentWorldPosition;

void main()
{
    for (int face = 0; face < 6; ++face)
    {
        for (int vertex = 0; vertex < 3; ++vertex)
        {
            gl_Layer = face;
            fragmentWorldPosition = gl_in[vertex].gl_Position.xyz;
            gl_Position = shadowMatrices[face] * gl_in[vertex].gl_Position;
            EmitVertex();
        }
        EndPrimitive();
    }
}
)glsl";

    inline constexpr std::string_view depthFragment = R"glsl(
#version 460 core
in vec3 fragmentWorldPosition;
uniform vec3 lightPosition;
uniform float farPlane;

void main()
{
    gl_FragDepth = length(fragmentWorldPosition - lightPosition) / farPlane;
}
)glsl";

    inline constexpr std::string_view sceneFragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
uniform samplerCube depthCube;
uniform vec3 lightPosition;
uniform vec3 tint;
uniform float farPlane;
uniform float bias;
uniform float pcfRadius;
uniform float screenWidth;
uniform int shadowsEnabled;
uniform int usePCF;
uniform int viewMode;
uniform int marker;
out vec4 color;

const vec3 offsets[20] = vec3[20](
    vec3(1,1,1), vec3(1,-1,1), vec3(-1,-1,1), vec3(-1,1,1),
    vec3(1,1,-1), vec3(1,-1,-1), vec3(-1,-1,-1), vec3(-1,1,-1),
    vec3(1,1,0), vec3(1,-1,0), vec3(-1,-1,0), vec3(-1,1,0),
    vec3(1,0,1), vec3(-1,0,1), vec3(1,0,-1), vec3(-1,0,-1),
    vec3(0,1,1), vec3(0,-1,1), vec3(0,-1,-1), vec3(0,1,-1)
);

void main()
{
    if (marker != 0)
    {
        color = vec4(1.0, 0.8, 0.3, 1.0);
        return;
    }

    vec3 fromLight = worldPosition - lightPosition;
    float distance = length(fromLight);
    vec3 toLight = -fromLight / max(distance, 0.0001);
    vec3 n = normalize(worldNormal);
    float diffuse = max(dot(n, toLight), 0.0);
    float hardVisibility = 1.0;
    float softVisibility = 1.0;
    if (shadowsEnabled != 0 && distance > 0.0001 && distance < farPlane)
    {
        float storedDistance = texture(depthCube, fromLight).r * farPlane;
        hardVisibility = distance - bias <= storedDistance ? 1.0 : 0.0;
        softVisibility = 0.0;
        for (int i = 0; i < 20; ++i)
        {
            vec3 sampleDirection = fromLight + offsets[i] * pcfRadius;
            // Avoid an undefined zero cubemap direction near the light.
            if (dot(sampleDirection, sampleDirection) < 0.00000001)
            {
                softVisibility += hardVisibility;
                continue;
            }
            float closest = texture(depthCube, sampleDirection).r * farPlane;
            softVisibility += distance - bias <= closest ? 1.0 : 0.0;
        }
        softVisibility /= 20.0;
    }
    bool soft = usePCF != 0;
    if (viewMode == 2)
    {
        soft = gl_FragCoord.x >= screenWidth * 0.5;
    }
    float visibility = soft ? softVisibility : hardVisibility;
    float attenuation = 1.0 / (1.0 + 0.10 * distance + 0.055 * distance * distance);
    vec3 result = tint * (0.12 + visibility * diffuse * attenuation * 2.2);
    if (viewMode == 1) result = vec3(visibility);
    if (viewMode == 2 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(result, 1.0);
}
)glsl";

    inline constexpr std::string_view previewFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform samplerCube depthCube;
uniform int face;
out vec4 color;

void main()
{
    vec2 p = uv * 2.0 - 1.0;
    vec3 direction;
    if (face == 0) direction = vec3(1, -p.y, -p.x);
    else if (face == 1) direction = vec3(-1, -p.y, p.x);
    else if (face == 2) direction = vec3(p.x, 1, p.y);
    else if (face == 3) direction = vec3(p.x, -1, -p.y);
    else if (face == 4) direction = vec3(p.x, -p.y, 1);
    else direction = vec3(-p.x, -p.y, -1);
    float normalizedDistance = texture(depthCube, direction).r;
    color = vec4(vec3(normalizedDistance), 1.0);
}
)glsl";

    class DepthCube final
    {
    public:
        DepthCube() = default;
        DepthCube(const DepthCube&) = delete;
        DepthCube& operator=(const DepthCube&) = delete;

        void Create(int size)
        {
            glCreateFramebuffers(1, &_framebuffer);
            glCreateTextures(GL_TEXTURE_CUBE_MAP, 1, &_texture);
            glTextureStorage2D(_texture, 1, GL_DEPTH_COMPONENT24, size, size);
            glTextureParameteri(_texture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTextureParameteri(_texture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTextureParameteri(_texture, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_texture, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_texture, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
            glTextureParameteri(_texture, GL_TEXTURE_COMPARE_MODE, GL_NONE);
            // Attach the entire cubemap as a layered depth attachment.
            glNamedFramebufferTexture(_framebuffer, GL_DEPTH_ATTACHMENT, _texture, 0);
            glNamedFramebufferDrawBuffer(_framebuffer, GL_NONE);
            glNamedFramebufferReadBuffer(_framebuffer, GL_NONE);
            if (glCheckNamedFramebufferStatus(_framebuffer, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                Destroy();
                throw std::runtime_error("Failed to create layered point shadow cubemap");
            }
        }

        void Bind() const
        {
            glBindFramebuffer(GL_FRAMEBUFFER, _framebuffer);
        }

        GLuint Texture() const
        {
            return _texture;
        }

        void Destroy()
        {
            glDeleteFramebuffers(1, &_framebuffer);
            glDeleteTextures(1, &_texture);
            _framebuffer = 0;
            _texture = 0;
        }

    private:
        GLuint _framebuffer{};
        GLuint _texture{};
    };
}

namespace Eugenix
{
    class LearnOpenGLPointShadowsApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            SilhouetteTutorial::BuildProgram(
                _depthProgram,
                LearnPointShadows::depthVertex,
                LearnPointShadows::depthFragment,
                LearnPointShadows::depthGeometry
            );
            _sceneProgram = MakeShaderProgram(PointShadow43::sceneVertex, LearnPointShadows::sceneFragment);
            _previewProgram = MakeShaderProgram(PointShadow43::previewVertex, LearnPointShadows::previewFragment);
            createGeometry();
            _screenArray.Create();
            _depthCube.Create(shadowSize);
            _wasSeamless = glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS) == GL_TRUE;
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_animateLight)
            {
                _time += deltaTime;
            }
        }

        void onRender() override
        {
            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            const glm::vec3 lightPosition = _lightPosition + glm::vec3(
                _animateLight ? 1.2f * std::cos(_time * 0.6f) : 0.0f,
                0.0f,
                _animateLight ? 1.2f * std::sin(_time * 0.6f) : 0.0f
            );
            const std::array<glm::vec3, 6> directions =
            {{
                { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 },
                { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }
            }};
            const std::array<glm::vec3, 6> upVectors =
            {{
                { 0, -1, 0 }, { 0, -1, 0 }, { 0, 0, 1 },
                { 0, 0, -1 }, { 0, -1, 0 }, { 0, -1, 0 }
            }};
            const auto lightProjection = glm::perspective(glm::radians(90.0f), 1.0f, nearPlane, farPlane);

            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
            _depthCube.Bind();
            OpenGL::Commands::Viewport(0, 0, shadowSize, shadowSize);
            glClear(GL_DEPTH_BUFFER_BIT);
            _depthProgram.Bind();
            _depthProgram.SetUniform("lightPosition", lightPosition);
            _depthProgram.SetUniform("farPlane", farPlane);
            for (size_t face = 0; face < directions.size(); ++face)
            {
                const auto lightView = glm::lookAt(lightPosition, lightPosition + directions[face], upVectors[face]);
                _depthProgram.SetUniform("shadowMatrices[" + std::to_string(face) + "]", lightProjection * lightView);
            }
            _meshArray.Bind();
            drawScene(_depthProgram);

            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glClearColor(0.035f, 0.050f, 0.075f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            glBindSampler(0, 0);
            glBindTextureUnit(0, _depthCube.Texture());
            if (_viewMode >= 3)
            {
                glDisable(GL_DEPTH_TEST);
                _previewProgram.Bind();
                _previewProgram.SetUniform("depthCube", 0);
                _previewProgram.SetUniform("face", _viewMode - 3);
                _screenArray.Bind();
                OpenGL::Commands::DrawVertices(PrimitiveType::Triangles, 3);
                glEnable(GL_DEPTH_TEST);
                return;
            }

            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();
            _sceneProgram.Bind();
            _sceneProgram.SetUniform("viewProjection", viewProjection);
            _sceneProgram.SetUniform("lightPosition", lightPosition);
            _sceneProgram.SetUniform("depthCube", 0);
            _sceneProgram.SetUniform("farPlane", farPlane);
            _sceneProgram.SetUniform("bias", _bias);
            _sceneProgram.SetUniform("pcfRadius", _pcfRadius);
            _sceneProgram.SetUniform("screenWidth", float(width()));
            _sceneProgram.SetUniform("shadowsEnabled", _shadows);
            _sceneProgram.SetUniform("usePCF", _pcf);
            _sceneProgram.SetUniform("viewMode", _viewMode);
            _sceneProgram.SetUniform("marker", false);
            _meshArray.Bind();
            drawScene(_sceneProgram);
            drawObject(_sceneProgram, lightPosition, { 0.10f, 0.10f, 0.10f }, { 1.0f, 0.8f, 0.3f }, 0.0f, true);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 265.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Point Shadows");
            ImGui::PushItemWidth(200.0f);
            const char* views[] =
            {
                "Scene", "Shadow visibility", "Split: hard | PCF",
                "Depth +X", "Depth -X", "Depth +Y", "Depth -Y", "Depth +Z", "Depth -Z"
            };
            ImGui::Combo("View", &_viewMode, views, IM_ARRAYSIZE(views));
            ImGui::Checkbox("Enable shadows", &_shadows);
            ImGui::Checkbox("PCF 20 samples", &_pcf);
            ImGui::SliderFloat("PCF radius", &_pcfRadius, 0.0f, 0.6f, "%.3f");
            ImGui::SliderFloat("Distance bias", &_bias, 0.0f, 0.20f, "%.3f");
            if (ImGui::SliderFloat3("Light position", &_lightPosition.x, -4.0f, 4.0f))
            {
                _animateLight = false;
            }
            ImGui::Checkbox("Animate light", &_animateLight);
            ImGui::Text("Depth cubemap: %d x %d per face", shadowSize, shadowSize);
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::PopItemWidth();
            ImGui::End();
        }

        void onCleanup() override
        {
            if (!_wasSeamless)
            {
                glDisable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
            }
            _depthCube.Destroy();
            _meshArray.Destroy();
            _screenArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _depthProgram.Destroy();
            _sceneProgram.Destroy();
            _previewProgram.Destroy();
        }

    private:
        void drawObject(Render::OpenGL::ShaderProgram& program, const glm::vec3& position, const glm::vec3& scale, const glm::vec3& tint, float angle = 0.0f, bool marker = false)
        {
            auto model = glm::translate(glm::mat4(1.0f), position);
            model = glm::rotate(model, angle, glm::vec3(0.0f, 1.0f, 0.0f));
            model = glm::scale(model, scale);
            program.SetUniform("model", model);
            program.SetUniform("tint", tint);
            program.SetUniform("marker", marker);
            Render::OpenGL::Commands::DrawIndexed(
                Render::PrimitiveType::Triangles,
                _indexCount,
                Render::DataType::UInt
            );
        }

        void drawScene(Render::OpenGL::ShaderProgram& program)
        {
            drawObject(program, { 0.0f, -1.15f, 0.0f }, { 5.0f, 0.15f, 5.0f }, { 0.56f, 0.61f, 0.66f });
            drawObject(program, { 0.0f, 1.2f, -4.8f }, { 5.0f, 2.2f, 0.15f }, { 0.48f, 0.55f, 0.63f });
            drawObject(program, { -1.9f, -0.15f, -1.1f }, { 0.6f, 0.85f, 0.6f }, { 0.84f, 0.35f, 0.12f }, 0.3f);
            drawObject(program, { 1.8f, -0.35f, -1.3f }, { 0.6f, 0.65f, 0.6f }, { 0.15f, 0.48f, 0.8f }, -0.2f);
            drawObject(program, { 0.0f, -0.55f, 2.3f }, { 0.45f, 0.45f, 0.45f }, { 0.35f, 0.72f, 0.25f }, 0.4f);
        }

        void createGeometry()
        {
            using namespace Render;
            using Deferred35::Vertex;
            const std::array<glm::vec3, 6> normals =
            {{
                { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 },
                { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }
            }};
            const std::array<glm::vec3, 6> tangents =
            {{
                { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, 1 },
                { 0, 0, 1 }, { 1, 0, 0 }, { 1, 0, 0 }
            }};
            const std::array<glm::vec2, 4> uvs = {{{ 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 }}};
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            for (size_t face = 0; face < normals.size(); ++face)
            {
                const auto n = normals[face];
                const auto u = tangents[face];
                const auto v = glm::cross(n, u);
                const std::array<glm::vec3, 4> corners = { n - u - v, n + u - v, n + u + v, n - u + v };
                const auto first = static_cast<uint32_t>(vertices.size());
                for (size_t i = 0; i < corners.size(); ++i)
                {
                    vertices.push_back({ corners[i], n, uvs[i] });
                }
                indices.insert(indices.end(), { first, first + 1, first + 2, first, first + 2, first + 3 });
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _vertices.Create();
            _vertices.Storage(Core::MakeData(vertices));
            _indices.Create();
            _indices.Storage(Core::MakeData(indices));
            _meshArray.Create();
            _meshArray.AttachVertices(0, _vertices, sizeof(Vertex));
            _meshArray.AttachIndices(_indices);
            _meshArray.Attribute({ 0, 3, DataType::Float, false, offsetof(Vertex, position) });
            _meshArray.Attribute({ 1, 3, DataType::Float, false, offsetof(Vertex, normal) });
        }

        static constexpr int shadowSize = 512;
        static constexpr float nearPlane = 0.1f;
        static constexpr float farPlane = 18.0f;
        Camera _camera
        {
            glm::vec3(7.0f, 5.5f, 11.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -122.0f,
            -20.0f,
            4.0f,
            0.12f
        };
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::VertexArray _meshArray;
        Render::OpenGL::VertexArray _screenArray;
        Render::OpenGL::ShaderProgram _depthProgram;
        Render::OpenGL::ShaderProgram _sceneProgram;
        Render::OpenGL::ShaderProgram _previewProgram;
        LearnPointShadows::DepthCube _depthCube;
        glm::vec3 _lightPosition{ 1.8f, 2.4f, 0.0f };
        uint32_t _indexCount{};
        float _bias{ 0.045f };
        float _pcfRadius{ 0.12f };
        float _time{};
        int _viewMode{};
        bool _shadows{ true };
        bool _pcf{ true };
        bool _animateLight{};
        bool _wasSeamless{};
    };
}

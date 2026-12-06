#pragma once

#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <random>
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

namespace Eugenix::LearnInstancing
{
    struct QuadVertex
    {
        glm::vec2 position;
        glm::vec3 color;
    };

    struct MeshVertex
    {
        glm::vec3 position;
        glm::vec3 normal;
    };

    inline constexpr std::string_view quadVertex = R"glsl(
#version 460 core
layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
layout(location = 2) in vec2 instanceOffset;
uniform int useInstanceAttribute;
uniform float aspectCorrection;
out vec3 vertexColor;

void main()
{
    int x = gl_InstanceID % 10;
    int y = gl_InstanceID / 10;
    vec2 calculatedOffset = (vec2(x, y) - 4.5) * 0.18;
    vec2 offset = useInstanceAttribute != 0 ? instanceOffset : calculatedOffset;
    vec2 point = (position + offset) * vec2(aspectCorrection, 1.0);
    gl_Position = vec4(point, 0.0, 1.0);
    vertexColor = color;
}
)glsl";

    inline constexpr std::string_view quadFragment = R"glsl(
#version 460 core
in vec3 vertexColor;
out vec4 color;

void main()
{
    color = vec4(vertexColor, 1.0);
}
)glsl";

    inline constexpr std::string_view asteroidVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in mat4 instanceWorld;
uniform mat4 viewProjection;
uniform mat4 singleWorld;
uniform int useInstancing;
uniform int singleIndex;
out vec3 worldPosition;
out vec3 worldNormal;
flat out int instanceIndex;

void main()
{
    mat4 world = useInstancing != 0 ? instanceWorld : singleWorld;
    vec4 p = world * vec4(position, 1.0);
    worldPosition = p.xyz;
    // All transforms in this sample use uniform positive scale.
    worldNormal = normalize(mat3(world) * normal);
    instanceIndex = useInstancing != 0 ? gl_InstanceID : singleIndex;
    gl_Position = viewProjection * p;
}
)glsl";

    inline constexpr std::string_view asteroidFragment = R"glsl(
#version 460 core
in vec3 worldPosition;
in vec3 worldNormal;
flat in int instanceIndex;
uniform int planet;
out vec4 color;

void main()
{
    vec3 n = normalize(worldNormal);
    vec3 light = normalize(vec3(0.5, 1.0, 0.7));
    float diffuse = max(dot(n, light), 0.0);
    const vec3 rockColors[4] = vec3[4](
        vec3(0.52, 0.40, 0.29), vec3(0.42, 0.43, 0.45),
        vec3(0.59, 0.49, 0.38), vec3(0.38, 0.33, 0.29)
    );
    vec3 base = planet != 0 ? vec3(0.08, 0.30, 0.65) : rockColors[instanceIndex % 4];
    if (planet != 0)
    {
        float stripe = 0.65 + 0.35 * sin(n.y * 18.0 + n.x * 2.0);
        base *= stripe;
    }
    color = vec4(base * (0.18 + 0.82 * diffuse), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class LearnOpenGLInstancingApp final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _quadProgram = MakeShaderProgram(LearnInstancing::quadVertex, LearnInstancing::quadFragment);
            _asteroidProgram = MakeShaderProgram(LearnInstancing::asteroidVertex, LearnInstancing::asteroidFragment);
            createQuads();
            createAsteroidField();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            if (_exercise == 1)
            {
                _camera.keyControl(getKeys(), deltaTime);
                _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            }
        }

        void onRender() override
        {
            using namespace Render;
            if (width() <= 0 || height() <= 0)
            {
                return;
            }
            OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_BLEND);
            glDisable(GL_CULL_FACE);
            glDepthMask(GL_TRUE);
            glClearColor(0.015f, 0.025f, 0.055f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            if (_exercise == 0)
            {
                glDisable(GL_DEPTH_TEST);
                _quadProgram.Bind();
                _quadProgram.SetUniform("useInstanceAttribute", _useOffsets);
                _quadProgram.SetUniform("aspectCorrection", float(height()) / float(width()));
                _quadArray.Bind();
                glDrawArraysInstanced(GL_TRIANGLES, 0, 6, 100);
                glEnable(GL_DEPTH_TEST);
                _drawCalls = 1;
                _submissionMs = 0.0f;
                return;
            }

            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            const auto viewProjection = glm::perspective(
                glm::radians(50.0f),
                float(width()) / float(height()),
                0.1f,
                150.0f
            ) * _camera.CalculateViewMatrix();
            _asteroidProgram.Bind();
            _asteroidProgram.SetUniform("viewProjection", viewProjection);
            _asteroidProgram.SetUniform("useInstancing", false);
            _asteroidProgram.SetUniform("planet", true);
            _asteroidProgram.SetUniform("singleIndex", 0);
            _asteroidProgram.SetUniform("singleWorld", glm::scale(glm::mat4(1.0f), glm::vec3(3.0f)));
            _planetArray.Bind();
            OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);

            _asteroidProgram.SetUniform("planet", false);
            _asteroidProgram.SetUniform("useInstancing", _instanced);
            _rockArray.Bind();
            const auto start = std::chrono::steady_clock::now();
            if (_instanced)
            {
                OpenGL::Commands::DrawIndexedInstanced(
                    PrimitiveType::Triangles,
                    _indexCount,
                    DataType::UInt,
                    static_cast<uint32_t>(_count)
                );
                _drawCalls = 1;
            }
            else
            {
                for (int i = 0; i < _count; ++i)
                {
                    _asteroidProgram.SetUniform("singleWorld", _matrices[i]);
                    _asteroidProgram.SetUniform("singleIndex", i);
                    OpenGL::Commands::DrawIndexed(PrimitiveType::Triangles, _indexCount, DataType::UInt);
                }
                _drawCalls = static_cast<uint32_t>(_count);
            }
            _submissionMs = std::chrono::duration<float, std::milli>(
                std::chrono::steady_clock::now() - start
            ).count();
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(450.0f, 240.0f), ImGuiCond_Appearing);
            ImGui::Begin("LearnOpenGL: Instancing");
            const char* exercises[] = { "100 quads", "Asteroid field" };
            ImGui::Combo("Exercise", &_exercise, exercises, IM_ARRAYSIZE(exercises));
            if (_exercise == 0)
            {
                ImGui::Checkbox("Use instanced offset attribute", &_useOffsets);
                ImGui::TextUnformatted("Off: gl_InstanceID computes grid coordinates.");
                ImGui::TextUnformatted("On: offsets come from a buffer with divisor 1.");
                ImGui::TextUnformatted("100 quads, 1 draw call.");
            }
            else
            {
                ImGui::Checkbox("Use instanced draw", &_instanced);
                ImGui::SliderInt("Asteroids", &_count, 1, maxInstances);
                ImGui::Text("Asteroid draw calls: %u", _drawCalls);
                ImGui::Text("CPU submission: %.3f ms", _submissionMs);
                ImGui::TextWrapped("Timing excludes setup, GPU execution and the planet draw.");
                ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            }
            ImGui::End();
        }

        void onCleanup() override
        {
            _quadArray.Destroy();
            _quadVertices.Destroy();
            _quadOffsets.Destroy();
            _planetArray.Destroy();
            _rockArray.Destroy();
            _planetVertices.Destroy();
            _rockVertices.Destroy();
            _meshIndices.Destroy();
            _instanceBuffer.Destroy();
            _quadProgram.Destroy();
            _asteroidProgram.Destroy();
        }

    private:
        void createQuads()
        {
            using namespace Render;
            using LearnInstancing::QuadVertex;
            const std::array<QuadVertex, 6> vertices =
            {{
                { { -0.07f,  0.07f }, { 1.0f, 0.20f, 0.20f } },
                { {  0.07f, -0.07f }, { 0.20f, 1.0f, 0.20f } },
                { { -0.07f, -0.07f }, { 0.20f, 0.20f, 1.0f } },
                { { -0.07f,  0.07f }, { 1.0f, 0.20f, 0.20f } },
                { {  0.07f,  0.07f }, { 0.20f, 1.0f, 1.0f } },
                { {  0.07f, -0.07f }, { 0.20f, 1.0f, 0.20f } }
            }};
            std::array<glm::vec2, 100> offsets{};
            for (int i = 0; i < 100; ++i)
            {
                offsets[i] = glm::vec2(float(i % 10) - 4.5f, float(i / 10) - 4.5f) * 0.18f;
            }
            _quadVertices.Create();
            _quadVertices.Storage({ vertices.data(), sizeof(vertices) });
            _quadOffsets.Create();
            _quadOffsets.Storage({ offsets.data(), sizeof(offsets) });
            _quadArray.Create();
            _quadArray.AttachVertices(0, _quadVertices, sizeof(QuadVertex));
            _quadArray.AttachVertices(1, _quadOffsets, sizeof(glm::vec2));
            _quadArray.Attribute({ 0, 2, DataType::Float, false, offsetof(QuadVertex, position), 0 });
            _quadArray.Attribute({ 1, 3, DataType::Float, false, offsetof(QuadVertex, color), 0 });
            _quadArray.Attribute({ 2, 2, DataType::Float, false, 0, 1 });
            _quadArray.BindingDivisor(1, 1);
        }

        void createAsteroidField()
        {
            using namespace Render;
            using LearnInstancing::MeshVertex;
            constexpr int rings = 10;
            constexpr int segments = 16;
            constexpr float pi = 3.14159265358979323846f;
            std::vector<MeshVertex> planetVertices;
            std::vector<MeshVertex> rockVertices;
            std::vector<uint32_t> indices;
            for (int y = 0; y <= rings; ++y)
            {
                const float theta = pi * float(y) / float(rings);
                for (int x = 0; x <= segments; ++x)
                {
                    const float phi = 2.0f * pi * float(x) / float(segments);
                    const glm::vec3 n(std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi));
                    const float variation = 0.82f + 0.12f * std::sin(3.0f * phi) * std::sin(theta) + 0.08f * std::cos(5.0f * theta);
                    planetVertices.push_back({ n, n });
                    rockVertices.push_back({ n * variation, n });
                }
            }
            for (int y = 0; y < rings; ++y)
            {
                for (int x = 0; x < segments; ++x)
                {
                    const uint32_t a = static_cast<uint32_t>(y * (segments + 1) + x);
                    const uint32_t b = a + segments + 1;
                    indices.insert(indices.end(), { a, a + 1, b, a + 1, b + 1, b });
                }
            }
            _indexCount = static_cast<uint32_t>(indices.size());
            _planetVertices.Create();
            _planetVertices.Storage(Core::MakeData(planetVertices));
            _rockVertices.Create();
            _rockVertices.Storage(Core::MakeData(rockVertices));
            _meshIndices.Create();
            _meshIndices.Storage(Core::MakeData(indices));

            std::mt19937 generator(2026);
            std::uniform_real_distribution<float> radialOffset(-2.2f, 2.2f);
            std::uniform_real_distribution<float> heightOffset(-0.9f, 0.9f);
            std::uniform_real_distribution<float> scaleDistribution(0.08f, 0.27f);
            std::uniform_real_distribution<float> angleDistribution(0.0f, 2.0f * pi);
            _matrices.reserve(maxInstances);
            for (int i = 0; i < maxInstances; ++i)
            {
                // A fixed-seed random angle keeps every prefix distributed around the ring.
                const float angle = angleDistribution(generator);
                const float radius = 10.0f + radialOffset(generator);
                const glm::vec3 position(std::sin(angle) * radius, heightOffset(generator), std::cos(angle) * radius);
                auto model = glm::translate(glm::mat4(1.0f), position);
                model = glm::rotate(model, angleDistribution(generator), glm::normalize(glm::vec3(0.4f, 0.6f, 0.8f)));
                model = glm::scale(model, glm::vec3(scaleDistribution(generator)));
                _matrices.push_back(model);
            }
            _instanceBuffer.Create();
            _instanceBuffer.Storage(Core::MakeData(_matrices));
            _planetArray.Create();
            _planetArray.AttachVertices(0, _planetVertices, sizeof(MeshVertex));
            _planetArray.AttachIndices(_meshIndices);
            _planetArray.Attribute({ 0, 3, DataType::Float, false, offsetof(MeshVertex, position), 0 });
            _planetArray.Attribute({ 1, 3, DataType::Float, false, offsetof(MeshVertex, normal), 0 });

            _rockArray.Create();
            _rockArray.AttachVertices(0, _rockVertices, sizeof(MeshVertex));
            _rockArray.AttachVertices(1, _instanceBuffer, sizeof(glm::mat4));
            _rockArray.AttachIndices(_meshIndices);
            _rockArray.Attribute({ 0, 3, DataType::Float, false, offsetof(MeshVertex, position), 0 });
            _rockArray.Attribute({ 1, 3, DataType::Float, false, offsetof(MeshVertex, normal), 0 });
            for (uint32_t column = 0; column < 4; ++column)
            {
                _rockArray.Attribute({ 2 + column, 4, DataType::Float, false, static_cast<uint32_t>(column * sizeof(glm::vec4)), 1 });
            }
            _rockArray.BindingDivisor(1, 1);
        }

        static constexpr int maxInstances = 10000;
        Camera _camera
        {
            glm::vec3(0.0f, 15.0f, 28.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            -28.0f,
            8.0f,
            0.12f
        };
        Render::OpenGL::Buffer _quadVertices;
        Render::OpenGL::Buffer _quadOffsets;
        Render::OpenGL::Buffer _planetVertices;
        Render::OpenGL::Buffer _rockVertices;
        Render::OpenGL::Buffer _meshIndices;
        Render::OpenGL::Buffer _instanceBuffer;
        Render::OpenGL::VertexArray _quadArray;
        Render::OpenGL::VertexArray _planetArray;
        Render::OpenGL::VertexArray _rockArray;
        Render::OpenGL::ShaderProgram _quadProgram;
        Render::OpenGL::ShaderProgram _asteroidProgram;
        std::vector<glm::mat4> _matrices;
        uint32_t _indexCount{};
        uint32_t _drawCalls{};
        float _submissionMs{};
        int _exercise{};
        int _count{ 2000 };
        bool _useOffsets{ true };
        bool _instanced{ true };
    };
}

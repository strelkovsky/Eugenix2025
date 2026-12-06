#pragma once

#include <algorithm>
#include <cmath>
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

namespace Eugenix::ComputeParticlesTutorial
{
    inline constexpr std::string_view computeShader = R"glsl(
#version 460 core
layout(local_size_x = 128) in;

layout(std430, binding = 0) buffer Positions
{
    vec4 positions[];
};
layout(std430, binding = 1) buffer Velocities
{
    vec4 velocities[];
};

uniform uint particleCount;
uniform float deltaTime;
uniform float strength;
uniform float maxDistance;
uniform vec3 attractorA;
uniform vec3 attractorB;

vec3 attraction(vec3 offset)
{
    // Softening keeps acceleration finite at the attractor itself.
    float distanceSquared = dot(offset, offset) + 0.6 * 0.6;
    return strength * offset / (distanceSquared * sqrt(distanceSquared));
}

void main()
{
    uint id = gl_GlobalInvocationID.x;
    if (id >= particleCount)
    {
        return;
    }

    vec3 position = positions[id].xyz;
    vec3 velocity = velocities[id].xyz;
    vec3 acceleration = attraction(attractorA - position) + attraction(attractorB - position);
    velocity += acceleration * deltaTime;
    position += velocity * deltaTime;

    if (dot(position, position) > maxDistance * maxDistance ||
        any(isnan(position)) || any(isinf(position)))
    {
        float phase = float(id % 1024u) * 0.006135923;
        position = vec3(cos(phase), sin(phase), 0.1 * sin(phase * 3.0));
        velocity = vec3(-sin(phase), cos(phase), 0.0) * 1.5;
    }

    positions[id] = vec4(position, 1.0);
    velocities[id] = vec4(velocity, 0.0);
}
)glsl";

    inline constexpr std::string_view particleVertex = R"glsl(
#version 460 core
layout(location = 0) in vec4 position;
uniform mat4 viewProjection;
uniform float pointSize;

void main()
{
    gl_Position = viewProjection * position;
    gl_PointSize = pointSize;
}
)glsl";

    inline constexpr std::string_view markerVertex = R"glsl(
#version 460 core
uniform mat4 viewProjection;
uniform vec3 attractorA;
uniform vec3 attractorB;
uniform float pointSize;

void main()
{
    vec3 position = gl_VertexID == 0 ? attractorA : attractorB;
    gl_Position = viewProjection * vec4(position, 1.0);
    gl_PointSize = pointSize;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
uniform vec4 pointColor;
out vec4 color;

void main()
{
    float radius = length(gl_PointCoord * 2.0 - 1.0);
    if (radius > 1.0)
    {
        discard;
    }
    float alpha = pointColor.a * (1.0 - smoothstep(0.35, 1.0, radius));
    color = vec4(pointColor.rgb, alpha);
}
)glsl";

    inline Render::OpenGL::ShaderProgram MakeComputeProgram()
    {
        using namespace Render;
        auto stage = CreateStage(computeShader, ShaderStageType::Compute);
        OpenGL::ShaderProgram program;
        try
        {
            program.Create();
            program.AttachStage(stage).Build();
            stage.Destroy();
            return program;
        }
        catch (...)
        {
            stage.Destroy();
            if (program.NativeHandle())
            {
                program.Destroy();
            }
            throw;
        }
    }
}

namespace Eugenix
{
    class OGLDevComputeParticles57App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            using namespace Render;

            _computeProgram = ComputeParticlesTutorial::MakeComputeProgram();
            _particleProgram = MakeShaderProgram(
                ComputeParticlesTutorial::particleVertex,
                ComputeParticlesTutorial::fragmentShader
            );
            _markerProgram = MakeShaderProgram(
                ComputeParticlesTutorial::markerVertex,
                ComputeParticlesTutorial::fragmentShader
            );
            _positions.Create();
            _velocities.Create();
            _positions.Storage({ nullptr, maxParticles * sizeof(glm::vec4) }, GL_DYNAMIC_STORAGE_BIT);
            _velocities.Storage({ nullptr, maxParticles * sizeof(glm::vec4) }, GL_DYNAMIC_STORAGE_BIT);
            _particleArray.Create();
            _particleArray.AttachVertices(0, _positions, sizeof(glm::vec4));
            _particleArray.Attribute({ 0, 4, DataType::Float, false, 0 });
            _markerArray.Create();
            resetParticles();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (!_paused)
            {
                _accumulator += std::clamp(deltaTime, 0.0f, fixedStep * maxSteps);
            }
        }

        void onRender() override
        {
            using namespace Render;

            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, _positions.NativeHandle());
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, _velocities.NativeHandle());

            int steps = 0;
            while (!_paused && _accumulator >= fixedStep && steps < maxSteps)
            {
                _angle += 0.45f * fixedStep;
                const auto attractor = attractorPosition();
                _computeProgram.Bind();
                _computeProgram.SetUniform("particleCount", static_cast<uint32_t>(_particleCount));
                _computeProgram.SetUniform("deltaTime", fixedStep);
                _computeProgram.SetUniform("strength", _strength);
                _computeProgram.SetUniform("maxDistance", 25.0f);
                _computeProgram.SetUniform("attractorA", attractor);
                _computeProgram.SetUniform("attractorB", -attractor);
                const GLuint groups = (static_cast<GLuint>(_particleCount) + localSize - 1) / localSize;
                glDispatchCompute(groups, 1, 1);
                glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT | GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT);
                _accumulator -= fixedStep;
                ++steps;
            }

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glDisable(GL_CULL_FACE);
            glEnable(GL_DEPTH_TEST);
            glDepthMask(GL_TRUE);
            glClearColor(0.025f, 0.035f, 0.065f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();
            const auto attractor = attractorPosition();

            glEnable(GL_PROGRAM_POINT_SIZE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glDepthMask(GL_FALSE);
            _particleProgram.Bind();
            _particleProgram.SetUniform("viewProjection", viewProjection);
            _particleProgram.SetUniform("pointSize", _pointSize);
            _particleProgram.SetUniform("pointColor", glm::vec4(0.25f, 0.65f, 1.0f, 0.12f));
            _particleArray.Bind();
            glDrawArrays(GL_POINTS, 0, _particleCount);

            _markerProgram.Bind();
            _markerProgram.SetUniform("viewProjection", viewProjection);
            _markerProgram.SetUniform("attractorA", attractor);
            _markerProgram.SetUniform("attractorB", -attractor);
            _markerProgram.SetUniform("pointSize", 15.0f);
            _markerProgram.SetUniform("pointColor", glm::vec4(1.0f, 0.30f, 0.10f, 1.0f));
            _markerArray.Bind();
            glDrawArrays(GL_POINTS, 0, 2);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
            glDisable(GL_PROGRAM_POINT_SIZE);
        }

        void onDebugUI() override
        {
            ImGui::SetNextWindowPos(ImVec2(12.0f, 12.0f), ImGuiCond_Appearing);
            ImGui::SetNextWindowSize(ImVec2(390.0f, 200.0f), ImGuiCond_Appearing);
            ImGui::Begin("OGLDev video 57: Compute particles");
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderInt("Particles", &_particleCount, 1024, maxParticles);
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderFloat("Attraction", &_strength, 1.0f, 60.0f);
            ImGui::SetNextItemWidth(150.0f);
            ImGui::SliderFloat("Point size", &_pointSize, 1.0f, 6.0f);
            if (ImGui::Checkbox("Pause", &_paused))
            {
                _accumulator = 0.0f;
            }
            ImGui::SameLine();
            if (ImGui::Button("Reset"))
            {
                resetParticles();
            }
            ImGui::TextUnformatted("WASD / Q,E: move; hold RMB to look.");
            ImGui::TextUnformatted("Particles are simulated on the GPU.");
            ImGui::End();
        }

        void onCleanup() override
        {
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, 0);
            _particleArray.Destroy();
            _markerArray.Destroy();
            _positions.Destroy();
            _velocities.Destroy();
            _computeProgram.Destroy();
            _particleProgram.Destroy();
            _markerProgram.Destroy();
        }

    private:
        glm::vec3 attractorPosition() const
        {
            return glm::vec3(4.0f * std::cos(_angle), 4.0f * std::sin(_angle), 0.0f);
        }

        void resetParticles()
        {
            std::mt19937 random(57);
            std::uniform_real_distribution<float> distribution(-1.0f, 1.0f);
            std::vector<glm::vec4> positions(maxParticles);
            std::vector<glm::vec4> velocities(maxParticles);
            for (int i = 0; i < maxParticles; ++i)
            {
                const glm::vec3 p(distribution(random), distribution(random), distribution(random));
                positions[i] = glm::vec4(p * 1.2f, 1.0f);
                velocities[i] = glm::vec4(-p.y * 1.4f, p.x * 1.4f, p.z * 0.2f, 0.0f);
            }

            // Previous compute writes must be visible to subsequent buffer updates.
            glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
            _positions.Update(Core::MakeData(positions));
            _velocities.Update(Core::MakeData(velocities));
            _accumulator = 0.0f;
            _angle = 0.0f;
        }

        static constexpr int maxParticles = 65536;
        static constexpr GLuint localSize = 128;
        static constexpr float fixedStep = 1.0f / 120.0f;
        static constexpr int maxSteps = 8;

        Camera _camera
        {
            glm::vec3(0.0f, 0.0f, 25.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            0.0f,
            5.0f,
            0.12f
        };
        Render::OpenGL::Buffer _positions;
        Render::OpenGL::Buffer _velocities;
        Render::OpenGL::VertexArray _particleArray;
        Render::OpenGL::VertexArray _markerArray;
        Render::OpenGL::ShaderProgram _computeProgram;
        Render::OpenGL::ShaderProgram _particleProgram;
        Render::OpenGL::ShaderProgram _markerProgram;
        int _particleCount{ 32768 };
        float _strength{ 24.0f };
        float _pointSize{ 2.5f };
        float _angle{};
        float _accumulator{};
        bool _paused{};
    };
}

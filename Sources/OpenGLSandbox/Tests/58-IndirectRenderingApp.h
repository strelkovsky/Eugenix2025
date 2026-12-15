#pragma once
#include "SandboxCommon/Simulation/Indirect.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include <glm/gtc/matrix_transform.hpp>

#include "App/SandboxApp.h"
#include "SandboxCommon/UI/OGLDev/Geometry.h"
#include "Core/Data.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "TestUtils.h"

namespace Eugenix::IndirectRenderingTutorial
{
    inline constexpr std::string_view vertexShader = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;

struct ObjectData
{
    mat4 model;
    vec4 color;
};
layout(std430, binding = 0) readonly buffer Objects
{
    ObjectData objects[];
};

uniform mat4 viewProjection;
uniform int useIndirect;
uniform int directObjectIndex;
out vec3 worldPosition;
flat out vec3 objectColor;

void main()
{
    int objectIndex = useIndirect != 0 ? gl_DrawID : directObjectIndex;
    ObjectData object = objects[objectIndex];
    vec4 world = object.model * vec4(position, 1.0);
    worldPosition = world.xyz;
    objectColor = object.color.rgb;
    gl_Position = viewProjection * world;
}
)glsl";

    inline constexpr std::string_view fragmentShader = R"glsl(
#version 460 core
in vec3 worldPosition;
flat in vec3 objectColor;
out vec4 color;

void main()
{
    vec3 normal = normalize(cross(dFdx(worldPosition), dFdy(worldPosition)));
    vec3 light = normalize(vec3(0.5, 1.0, 0.7));
    float diffuse = abs(dot(normal, light));
    color = vec4(objectColor * (0.32 + 0.68 * diffuse), 1.0);
}
)glsl";
}

namespace Eugenix
{
    class OGLDevIndirectRendering58App final : public SandboxApp
    {
    protected:
        bool onInit() override
        {
            _program = MakeShaderProgram(
                IndirectRenderingTutorial::vertexShader,
                IndirectRenderingTutorial::fragmentShader
            );
            createGeometry();
            createDrawBuffers();
            glfwSetInputMode(WindowHandle(), GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            return true;
        }

        void onUpdate(float deltaTime) override
        {
            _camera.keyControl(getKeys(), deltaTime);
            _camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
            if (_settings.animate)
            {
                _time += deltaTime;
            }
        }

        void onRender() override
        {
            using namespace Render;

            OpenGL::Commands::Viewport(0, 0, width(), height());
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LESS);
            glDepthMask(GL_TRUE);
            glDisable(GL_CULL_FACE);
            glDisable(GL_BLEND);
            glClearColor(0.06f, 0.08f, 0.12f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            const auto viewProjection = glm::perspective(
                glm::radians(45.0f),
                float(width()) / float(height()),
                0.1f,
                100.0f
            ) * _camera.CalculateViewMatrix();

            _batch.Build(_camera.getCameraPosition(), _time, _settings.drawCount, &_queueStats,
                         _settings.indirect,
                         {viewProjection, Math::Frustum::NearNO,
                          _queueStats.frustumCulling, &_queueDebug});
            if (_batch.count == 0)
                return;

            _objects.Update({ _batch.objects.data(), _batch.count * sizeof(_batch.objects[0]) });
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, _objects.NativeHandle());
            _program.Bind(&_stateCache);
            _program.SetUniform("viewProjection", viewProjection);
            _program.SetUniform("useIndirect", _settings.indirect ? 1 : 0);
            _vertexArray.Bind(&_stateCache);

            if (_settings.indirect)
            {
                _drawCommands.Update({ _batch.commands.data(), _batch.count * sizeof(_batch.commands[0]) });
                glBindBuffer(GL_DRAW_INDIRECT_BUFFER, _drawCommands.NativeHandle());
                glMultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_INT, nullptr, _batch.count, 0);
                glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
            }
            else
            {
                for (int i = 0; i < _batch.count; ++i)
                {
                    const auto& command = _batch.commands[i];
                    const auto offset = static_cast<uintptr_t>(command.firstIndex) * sizeof(uint32_t);
                    _program.SetUniform("directObjectIndex", i);
                    glDrawElementsBaseVertex(
                        GL_TRIANGLES,
                        static_cast<GLsizei>(command.count),
                        GL_UNSIGNED_INT,
                        reinterpret_cast<const void*>(offset),
                        command.baseVertex
                    );
                }
            }
        }

        void onDebugUI() override
        {
            Sandbox::UI::DrawIndirectRendering(_settings, maxDraws);
        }

        void onCleanup() override
        {
            glBindBuffer(GL_DRAW_INDIRECT_BUFFER, 0);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, 0);
            _vertexArray.Destroy();
            _vertices.Destroy();
            _indices.Destroy();
            _objects.Destroy();
            _drawCommands.Destroy();
            _program.Destroy();
        }

    private:
        void createGeometry()
        {
            using namespace Render;

            // Both meshes share a vertex buffer and an index buffer. Pyramid
            // indices start at zero and use baseVertex to address its vertices.
            using Sandbox::Simulation::Indirect::vertices;
            using Sandbox::Simulation::Indirect::indices;
            _vertices.Create();
            _vertices.Storage({ vertices.data(), sizeof(vertices) });
            _indices.Create();
            _indices.Storage({ indices.data(), sizeof(indices) });
            _vertexArray.Create();
            _vertexArray.AttachVertices(0, _vertices, sizeof(glm::vec3));
            _vertexArray.AttachIndices(_indices);
            _vertexArray.Attribute({ 0, 3, DataType::Float, false, 0 });
        }

        void createDrawBuffers()
        {
            _drawCommands.Create();
            _drawCommands.Storage({ nullptr, sizeof(_batch.commands) }, GL_DYNAMIC_STORAGE_BIT);
            _objects.Create();
            _objects.Storage({ nullptr, sizeof(_batch.objects) }, GL_DYNAMIC_STORAGE_BIT);
        }

        static constexpr int maxDraws = Sandbox::Simulation::Indirect::maxDraws;

        Camera _camera
        {
            glm::vec3(0.0f, 13.0f, 23.0f),
            glm::vec3(0.0f, 1.0f, 0.0f),
            -90.0f,
            -28.0f,
            6.0f,
            0.12f
        };
        Render::OpenGL::VertexArray _vertexArray;
        Render::OpenGL::Buffer _vertices;
        Render::OpenGL::Buffer _indices;
        Render::OpenGL::Buffer _objects;
        Render::OpenGL::Buffer _drawCommands;
        Render::OpenGL::ShaderProgram _program;
        Sandbox::Simulation::Indirect::DrawBatch _batch;
        Sandbox::UI::IndirectRenderingSettings _settings{.drawCount = maxDraws};
        float _time{};
    };
}

#pragma once

#include "Engine/Core/Log.h"
#include "Engine/Render/QueueDebug.h"
#include <glad/glad.h>
#include <glm/gtc/type_ptr.hpp>

namespace Eugenix::Render::OpenGL
{
    // Lives inside Run(), so the overlay releases its GL objects before the window is destroyed.
    class LineOverlay
    {
        using Vertex = Debug::DrawList::Vertex;

      public:
        LineOverlay() = default;
        LineOverlay(const LineOverlay&) = delete;
        LineOverlay& operator=(const LineOverlay&) = delete;

        ~LineOverlay()
        {
            if (pipeline)
                glDeleteProgramPipelines(1, &pipeline);
            if (vertex)
                glDeleteProgram(vertex);
            if (fragment)
                glDeleteProgram(fragment);
            if (vao)
                glDeleteVertexArrays(1, &vao);
            if (buffer)
                glDeleteBuffers(1, &buffer);
        }

        void Draw(QueueDebug& debug)
        {
            const auto points = debug.lines.Vertices(Debug::DrawList::Depth::Overlay);
            if (points.empty())
                return;
            if (!pipeline && !Initialize())
            {
                debug.Close();
                return;
            }

            GLint previousProgram{}, previousPipeline{}, previousArray{};
            glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
            glGetIntegerv(GL_PROGRAM_PIPELINE_BINDING, &previousPipeline);
            glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousArray);
            const auto depth = glIsEnabled(GL_DEPTH_TEST);
            const auto blend = glIsEnabled(GL_BLEND);

            glDisable(GL_DEPTH_TEST);
            glDisable(GL_BLEND);
            glUseProgram(0);
            glBindProgramPipeline(pipeline);
            glProgramUniformMatrix4fv(vertex, 0, 1, GL_FALSE, glm::value_ptr(debug.display));
            glNamedBufferData(buffer, points.size_bytes(), points.data(), GL_STREAM_DRAW);
            glBindVertexArray(vao);
            // G-buffer preview repeats the same scene in each quadrant.
            GLfloat viewport[4]{};
            if (debug.fourViews)
                glGetFloatv(GL_VIEWPORT, viewport);
            for (int i = 0; i < (debug.fourViews ? 4 : 1); ++i)
            {
                if (debug.fourViews)
                {
                    const float w = viewport[2] * .5f, h = viewport[3] * .5f;
                    glViewportIndexedf(0, viewport[0] + (i % 2) * w, viewport[1] + (i / 2) * h, w, h);
                }
                glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(points.size()));
            }
            if (debug.fourViews)
                glViewportIndexedfv(0, viewport);

            glBindVertexArray(previousArray);
            glBindProgramPipeline(previousPipeline);
            glUseProgram(previousProgram);
            if (depth)
                glEnable(GL_DEPTH_TEST);
            if (blend)
                glEnable(GL_BLEND);
            debug.lines.Clear();
        }

      private:
        GLuint pipeline{}, vertex{}, fragment{}, vao{}, buffer{};

        static GLuint Stage(GLenum type, const char* source)
        {
            const auto program = glCreateShaderProgramv(type, 1, &source);
            GLint linked{};
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            if (linked)
                return program;

            char error[1024]{};
            glGetProgramInfoLog(program, sizeof(error), nullptr, error);
            LogError("Debug line shader failed: {}", error);
            glDeleteProgram(program);
            return 0;
        }

        bool Initialize()
        {
            if (!vertex)
                vertex = Stage(GL_VERTEX_SHADER, R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;
layout(location = 0) uniform mat4 viewProjection;
layout(location = 0) out vec3 lineColor;
out gl_PerVertex { vec4 gl_Position; };

void main()
{
    gl_Position = viewProjection * vec4(position, 1.0);
    lineColor = color;
}
)glsl");
            if (!fragment)
                fragment = Stage(GL_FRAGMENT_SHADER, R"glsl(
#version 460 core
layout(location = 0) in vec3 lineColor;
layout(location = 0) out vec4 color;

void main()
{
    color = vec4(lineColor, 1.0);
}
)glsl");
            if (!vertex || !fragment)
                return false;

            glCreateProgramPipelines(1, &pipeline);
            glUseProgramStages(pipeline, GL_VERTEX_SHADER_BIT, vertex);
            glUseProgramStages(pipeline, GL_FRAGMENT_SHADER_BIT, fragment);
            glCreateBuffers(1, &buffer);
            glCreateVertexArrays(1, &vao);
            glVertexArrayVertexBuffer(vao, 0, buffer, 0, sizeof(Vertex));
            glVertexArrayAttribFormat(vao, 0, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, position));
            glVertexArrayAttribFormat(vao, 1, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, color));
            glVertexArrayAttribBinding(vao, 1, 0);
            glEnableVertexArrayAttrib(vao, 0);
            glEnableVertexArrayAttrib(vao, 1);
            return true;
        }
    };
} // namespace Eugenix::Render::OpenGL

#pragma once

#include <string_view>

#include <glad/glad.h>

#include "Render/OpenGL/Commands.h"

namespace Eugenix::Tutorial
{
    // One counterclockwise triangle covers the viewport. Its visible UVs span [0, 1].
    inline constexpr std::string_view fullscreenTriangleVertex = R"glsl(
#version 460 core
out vec2 uv;

void main()
{
    uv = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

    inline void DrawFullscreenTriangle(GLuint vertexArray)
    {
        glBindVertexArray(vertexArray);
        Render::OpenGL::Commands::DrawVertices(Render::PrimitiveType::Triangles, 3);
    }
}

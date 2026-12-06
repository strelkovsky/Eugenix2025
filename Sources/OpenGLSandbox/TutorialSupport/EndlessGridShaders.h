#pragma once

#include <string_view>

namespace Eugenix::Tutorial::EndlessGridShaders
{
    inline constexpr std::string_view gridVertexShader = R"glsl(
#version 460 core

uniform mat4 viewProjection;
uniform vec3 cameraPosition;
uniform float gridRadius;
out vec3 worldPosition;

const vec2 corners[6] = vec2[6](
    vec2(-1.0, -1.0), vec2( 1.0, -1.0), vec2( 1.0,  1.0),
    vec2(-1.0, -1.0), vec2( 1.0,  1.0), vec2(-1.0,  1.0)
);

void main()
{
    vec2 xz = cameraPosition.xz + corners[gl_VertexID] * gridRadius;
    worldPosition = vec3(xz.x, 0.0, xz.y);
    gl_Position = viewProjection * vec4(worldPosition, 1.0);
}
)glsl";

    inline constexpr std::string_view gridFragmentShader = R"glsl(
#version 460 core

in vec3 worldPosition;
uniform vec3 cameraPosition;
uniform float gridRadius;
uniform float cellSize;
uniform float minPixels;
uniform int showAxes;
out vec4 color;

float lineCoverage(vec2 coordinate, float spacing)
{
    vec2 grid = coordinate / spacing;
    vec2 width = max(fwidth(grid), vec2(0.00001));
    vec2 distanceToLine = abs(fract(grid + 0.5) - 0.5) / width;
    return 1.0 - clamp(min(distanceToLine.x, distanceToLine.y), 0.0, 1.0);
}

void main()
{
    vec2 position = worldPosition.xz;
    vec2 dx = dFdx(position);
    vec2 dy = dFdy(position);
    float worldPerPixel = max(max(length(dx), length(dy)), 0.00001);
    float lod = max(0.0, log(worldPerPixel * minPixels / cellSize) / log(10.0));
    float fineSize = cellSize * pow(10.0, floor(lod));
    float fine = lineCoverage(position, fineSize);
    float coarse = lineCoverage(position, fineSize * 10.0);
    float coverage = max(fine * (1.0 - fract(lod)), coarse);

    float fade = 1.0 - smoothstep(gridRadius * 0.55, gridRadius * 0.95,
                                  length(position - cameraPosition.xz));
    vec3 lineColor = mix(vec3(0.48, 0.54, 0.60), vec3(0.72, 0.78, 0.84), coarse);

    if (showAxes != 0)
    {
        vec2 axisWidth = max(fwidth(position), vec2(0.00001));
        float xAxis = 1.0 - clamp(abs(position.y) / axisWidth.y, 0.0, 1.0);
        float zAxis = 1.0 - clamp(abs(position.x) / axisWidth.x, 0.0, 1.0);
        lineColor = mix(lineColor, vec3(0.95, 0.30, 0.25), xAxis);
        lineColor = mix(lineColor, vec3(0.25, 0.55, 1.0), zAxis);
        coverage = max(coverage, max(xAxis, zAxis));
    }

    color = vec4(lineColor, coverage * fade * 0.85);
}
)glsl";

    inline constexpr std::string_view objectVertexShader = R"glsl(
#version 460 core

uniform mat4 viewProjection;
uniform mat4 model;
out vec3 worldNormal;

const vec3 vertices[8] = vec3[8](
    vec3(-0.5, -0.5, -0.5), vec3(0.5, -0.5, -0.5),
    vec3( 0.5,  0.5, -0.5), vec3(-0.5, 0.5, -0.5),
    vec3(-0.5, -0.5,  0.5), vec3(0.5, -0.5, 0.5),
    vec3( 0.5,  0.5,  0.5), vec3(-0.5, 0.5, 0.5)
);
const int indices[36] = int[36](
    0, 2, 1, 0, 3, 2,  4, 5, 6, 4, 6, 7,
    0, 4, 7, 0, 7, 3,  1, 2, 6, 1, 6, 5,
    3, 7, 6, 3, 6, 2,  0, 1, 5, 0, 5, 4
);
const vec3 normals[6] = vec3[6](
    vec3(0, 0, -1), vec3(0, 0, 1), vec3(-1, 0, 0),
    vec3(1, 0, 0), vec3(0, 1, 0), vec3(0, -1, 0)
);

void main()
{
    worldNormal = normals[gl_VertexID / 6];
    gl_Position = viewProjection * model * vec4(vertices[indices[gl_VertexID]], 1.0);
}
)glsl";

    inline constexpr std::string_view objectFragmentShader = R"glsl(
#version 460 core

in vec3 worldNormal;
uniform vec3 objectColor;
out vec4 color;

void main()
{
    float diffuse = max(dot(normalize(worldNormal), normalize(vec3(0.4, 1.0, 0.6))), 0.0);
    color = vec4(objectColor * (0.32 + 0.68 * diffuse), 1.0);
}
)glsl";
}

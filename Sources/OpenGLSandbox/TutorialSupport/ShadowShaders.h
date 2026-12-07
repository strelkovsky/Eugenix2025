#pragma once

#include <string_view>

namespace Eugenix::Tutorial::ShadowShaders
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
    inline constexpr std::string_view depthPreviewFragment = R"glsl(
#version 460 core
in vec2 uv;
layout(binding = 0) uniform sampler2D depthMap;
uniform vec2 depthRange;
out vec4 color;

void main()
{
    float depth = texture(depthMap, uv).r;
    float gray = clamp((depth - depthRange.x) / max(depthRange.y - depthRange.x, 0.001), 0.0, 1.0);
    color = vec4(vec3(gray), 1.0);
}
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

    inline constexpr std::string_view pointSceneVertex = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model, viewProjection;
out vec3 worldPosition, worldNormal;
void main() {
    vec4 p = model * vec4(position,1.0);
    worldPosition = p.xyz;
    worldNormal = transpose(inverse(mat3(model))) * normal;
    gl_Position = viewProjection * p;
}
)glsl";
}

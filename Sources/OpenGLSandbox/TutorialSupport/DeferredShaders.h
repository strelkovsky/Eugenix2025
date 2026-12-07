#pragma once

#include <string_view>

namespace Eugenix::Tutorial::DeferredShaders
{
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

    inline constexpr std::string_view lightVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
uniform mat4 transform;
void main() { gl_Position = transform * vec4(position, 1.0); }
)glsl";

    inline constexpr std::string_view directionalFragment = R"glsl(
#version 460 core
uniform sampler2D positions;
uniform sampler2D albedo;
uniform sampler2D normals;
uniform vec2 screenSize;
uniform vec3 eyePosition;
out vec4 color;
void main() {
    vec2 uv = gl_FragCoord.xy / screenSize;
    vec4 p = texture(positions, uv);
    if (p.a < 0.5) discard;
    vec3 n = normalize(texture(normals, uv).xyz);
    vec3 l = normalize(vec3(0.35, 1.0, 0.45));
    vec3 v = normalize(eyePosition - p.xyz);
    float diffuse = max(dot(n, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(reflect(-l, n), v), 0.0), 32.0) * 0.2 : 0.0;
    color = vec4(texture(albedo, uv).rgb * (0.10 + 0.30 * diffuse) + vec3(specular), 0.0);
}
)glsl";

    inline constexpr std::string_view pointFragment = R"glsl(
#version 460 core
uniform sampler2D positions;
uniform sampler2D albedo;
uniform sampler2D normals;
uniform vec2 screenSize;
uniform vec3 eyePosition;
uniform vec3 lightPosition;
uniform vec3 lightColor;
uniform float intensity;
uniform vec2 attenuationCoefficients;
out vec4 color;
void main() {
    vec2 uv = gl_FragCoord.xy / screenSize;
    vec4 p = texture(positions, uv);
    if (p.a < 0.5) discard;
    vec3 offset = lightPosition - p.xyz;
    float distanceToLight = length(offset);
    vec3 l = offset / max(distanceToLight, 0.0001);
    vec3 n = normalize(texture(normals, uv).xyz);
    vec3 v = normalize(eyePosition - p.xyz);
    float diffuse = max(dot(n, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(reflect(-l, n), v), 0.0), 32.0) * 0.3 : 0.0;
    float attenuation = 1.0 + attenuationCoefficients.x * distanceToLight + attenuationCoefficients.y * distanceToLight * distanceToLight;
    color = vec4((texture(albedo, uv).rgb * diffuse + vec3(specular)) * lightColor * intensity / attenuation, 0.0);
}
)glsl";
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 view;
    layout(offset=64) int displayMode;
    layout(offset=80) float intensity;
    layout(offset=96) float screenWidth;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D depthMap;
layout(binding=6) uniform sampler2D normalMap;
layout(binding=7) uniform sampler2D albedoMap;
layout(binding=8) uniform sampler2D rawAO;
layout(binding=9) uniform sampler2D filteredAO;

layout(location=0) out vec4 color;

void main()
{
    if (texture(depthMap, uv).r >= 1.0)
    {
        color = vec4(0.035, 0.05, 0.075, 1.0);
        return;
    }
    float raw = texture(rawAO, uv).r;
    float filtered = texture(filteredAO, uv).r;
    if (displayMode == 2 || displayMode == 3)
    {
        color = vec4(vec3(displayMode == 2 ? raw : filtered), 1.0);
        return;
    }
    vec3 normal = normalize(texture(normalMap, uv).xyz);
    vec3 light = normalize(mat3(view) * normalize(vec3(-0.4, 1.0, 0.5)));
    float diffuse = max(dot(normal, light), 0.0);
    vec3 scene = texture(albedoMap, uv).rgb * (0.50 + 0.45 * diffuse);
    bool enabled = displayMode == 0 || (displayMode == 4 && gl_FragCoord.x >= screenWidth * 0.5);
    vec3 result = scene * (enabled ? mix(1.0, filtered, intensity) : 1.0);
    if (displayMode == 4 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    color = vec4(result, 1.0);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) int gridSize;
    layout(offset=80) int wireframePass;
};


layout(location=0) in vec3 worldNormal;

layout(location=1) in vec2 uv;

layout(location=0) out vec4 color;

void main()
{
    if (wireframePass != 0)
    {
        color = vec4(0.04, 0.06, 0.08, 1.0);
        return;
    }
    vec3 normal = normalize(gl_FrontFacing ? worldNormal : -worldNormal);
    float light = 0.3 + 0.7 * abs(dot(normal, normalize(vec3(0.5, 0.8, 1.0))));
    float checker = mod(floor(uv.x * 10.0) + floor(uv.y * 10.0), 2.0);
    vec3 fabric = mix(vec3(0.12, 0.39, 0.62), vec3(0.28, 0.68, 0.84), checker);
    color = vec4(fabric * light, 1.0);
}

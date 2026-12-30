#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 inverseProjection;
    layout(offset=64) mat4 inverseView;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform samplerCube environment;

layout(location=0) out vec4 color;

void main()
{
    vec4 point = inverseProjection * vec4(uv * 2.0 - 1.0, 1.0, 1.0);
    vec3 ray = normalize(mat3(inverseView) * (point.xyz / point.w));
    color = vec4(texture(environment, ray).rgb * 0.55, 1.0);
}

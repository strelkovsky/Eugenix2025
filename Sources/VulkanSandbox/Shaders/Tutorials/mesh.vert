#version 460
#include "common.glsl"

layout(std430, binding = 1) readonly buffer Mesh
{
    Vertex vertices[];
};

layout(location = 0) out vec3 pos;
layout(location = 1) out vec3 normal;
layout(location = 2) out vec2 uv;
layout(location = 3) out vec4 tint;

void main()
{
    Vertex v = vertices[gl_VertexIndex];
    vec4 p = obj.model * v.position;
    pos = p.xyz;
    normal = normalize(transpose(inverse(mat3(obj.model))) * v.normal.xyz);
    uv = v.uv.xy;
    tint = obj.color;
    gl_Position = frame.vp * p;
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec2 center;
    layout(offset=16) vec2 halfSize;
    layout(offset=32) int textureIndex;
};


layout(location=0) out vec2 uv;

const vec2 corners[6] = vec2[6](
    vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0),
    vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0)
);

void projectVertex()
{
    vec2 corner = corners[gl_VertexIndex];
    uv = corner * 0.5 + 0.5;
    gl_Position = vec4(center + corner * halfSize, 0.0, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

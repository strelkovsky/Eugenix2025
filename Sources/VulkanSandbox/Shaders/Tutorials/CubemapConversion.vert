#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 inverseProjection;
    layout(offset=64) mat4 inverseView;
    layout(offset=128) int displayMode;
};


layout(location=0) out vec2 uv;

void projectVertex()
{
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    uv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

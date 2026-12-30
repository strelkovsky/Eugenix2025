#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) int gridSize;
    layout(offset=80) int wireframePass;
};


layout(location = 0) in vec4 position;
layout(location = 1) in vec4 normal;

layout(location=0) out vec3 worldNormal;

layout(location=1) out vec2 uv;

void projectVertex()
{
    worldNormal = normal.xyz;
    uv = vec2(gl_VertexIndex % gridSize, gl_VertexIndex / gridSize) / float(gridSize - 1);
    gl_Position = viewProjection * position;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

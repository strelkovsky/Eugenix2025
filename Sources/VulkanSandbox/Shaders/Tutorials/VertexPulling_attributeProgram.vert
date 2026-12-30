#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 transform;
    layout(offset=64) int selectedVertex;
};


layout(location = 0) in vec4 position;
layout(location = 1) in vec4 color;

layout(location=0) out vec3 vertexColor;

void projectVertex()
{
    vertexColor = gl_VertexIndex == selectedVertex ? vec3(1.0) : color.rgb;
    gl_Position = transform * position;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

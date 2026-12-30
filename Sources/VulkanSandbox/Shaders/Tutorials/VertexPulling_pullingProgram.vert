#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 transform;
    layout(offset=64) int selectedVertex;
};


struct Vertex
{
    vec4 position;
    vec4 color;
};

layout(std430, binding = 1) readonly buffer Vertices
{
    Vertex vertices[];
};

layout(location=0) out vec3 vertexColor;

void projectVertex()
{
    Vertex vertex = vertices[gl_VertexIndex];
    vertexColor = gl_VertexIndex == selectedVertex ? vec3(1.0) : vertex.color.rgb;
    gl_Position = transform * vertex.position;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

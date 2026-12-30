#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) int viewMode;
    layout(offset=80) vec2 viewportSize;
};


layout(location = 0) in vec3 position;

layout(std140, binding = 14) uniform Matrices
{
    mat4 projection;
    mat4 view;
};

layout(location=0) out VertexData
{
    vec3 vertexColor;
} vertexOut;

void projectVertex()
{
    int id = gl_VertexIndex % 3;
    vertexOut.vertexColor = id == 0 ? vec3(1.0, 0.1, 0.1) :
                            id == 1 ? vec3(0.1, 1.0, 0.1) : vec3(0.1, 0.1, 1.0);
    gl_Position = projection * view * model * vec4(position, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

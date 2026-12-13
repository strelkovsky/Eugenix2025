#version 460

layout(push_constant) uniform Transform
{
    mat4 viewProjection;
};

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;
layout(location = 0) out vec3 lineColor;

void main()
{
    gl_Position = viewProjection * vec4(position, 1.0);
    lineColor = color;
}

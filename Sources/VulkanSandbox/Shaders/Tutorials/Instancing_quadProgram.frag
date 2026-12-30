#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) int useInstanceAttribute;
    layout(offset=16) float aspectCorrection;
};


layout(location=0) in vec3 vertexColor;

layout(location=0) out vec4 color;

void main()
{
    color = vec4(vertexColor, 1.0);
}

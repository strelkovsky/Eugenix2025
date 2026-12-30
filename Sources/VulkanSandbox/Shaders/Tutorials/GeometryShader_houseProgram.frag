#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float houseSize;
    layout(offset=16) float aspectCorrection;
};


layout(location=0) in vec3 fragmentColor;

layout(location=0) out vec4 color;

void main()
{
    color = vec4(fragmentColor, 1.0);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float houseSize;
    layout(offset=16) float aspectCorrection;
};


layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
layout(location=0) out PointData
{
    vec3 color;
} pointOut;

void main()
{
    gl_Position = vec4(position, 0.0, 1.0);
    pointOut.color = color;
}

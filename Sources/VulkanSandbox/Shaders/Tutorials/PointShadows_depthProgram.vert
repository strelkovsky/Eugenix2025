#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) vec3 lightPosition;
    layout(offset=80) float farPlane;
    layout(offset=96) mat4 shadowMatrices[6];
};


layout(location = 0) in vec3 position;

void main()
{
    // The geometry shader transforms this world-space position per cubemap face.
    gl_Position = model * vec4(position, 1.0);
}

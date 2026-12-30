#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 transform;
    layout(offset=64) vec2 screenSize;
    layout(offset=80) vec3 eyePosition;
    layout(offset=96) vec3 lightPosition;
    layout(offset=112) vec3 lightColor;
    layout(offset=128) float intensity;
};


layout(location = 0) in vec3 position;

void projectVertex() { gl_Position = transform * vec4(position, 1.0); }

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

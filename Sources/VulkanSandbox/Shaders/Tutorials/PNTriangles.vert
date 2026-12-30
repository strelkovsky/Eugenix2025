#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float tessLevel;
    layout(offset=16) mat4 world;
    layout(offset=80) mat4 viewProjection;
    layout(offset=144) int pnEnabled;
    layout(offset=160) vec3 objectColor;
    layout(offset=176) int wireframePass;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;

layout(location=0) out vec3 normalVS;
void main() {
    gl_Position = vec4(position, 1.0);
    normalVS = normal;
}

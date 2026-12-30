#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec3 cameraPosition;
    layout(offset=16) float tessLevel;
    layout(offset=32) int adaptive;
    layout(offset=48) mat4 viewProjection;
    layout(offset=112) float displacement;
    layout(offset=128) int wireframePass;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec2 uv;

layout(location=0) out vec2 uvVS;
void main() {
    gl_Position = vec4(position, 1.0);
    uvVS = uv;
}

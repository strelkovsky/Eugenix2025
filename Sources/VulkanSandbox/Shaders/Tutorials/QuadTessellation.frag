#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float outerLeft;
    layout(offset=16) float outerBottom;
    layout(offset=32) float outerRight;
    layout(offset=48) float outerTop;
    layout(offset=64) float innerHorizontal;
    layout(offset=80) float innerVertical;
    layout(offset=96) mat4 viewProjection;
    layout(offset=160) int wireframePass;
};


layout(location=0) in vec2 uv;

layout(location=0) out vec4 color;

void main()
{
    vec3 surface = mix(vec3(0.12, 0.35, 0.60), vec3(0.40, 0.75, 0.75), uv.y);
    color = wireframePass != 0 ? vec4(0.03, 0.04, 0.06, 1.0) : vec4(surface, 1.0);
}

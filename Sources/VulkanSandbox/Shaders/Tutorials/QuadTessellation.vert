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


layout(location = 0) in vec3 position;

void main()
{
    gl_Position = vec4(position, 1.0);
}

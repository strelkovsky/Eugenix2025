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


layout(vertices = 4) out;

void main()
{
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;

    if (gl_InvocationID == 0)
    {
        gl_TessLevelOuter[0] = outerLeft;
        gl_TessLevelOuter[1] = outerBottom;
        gl_TessLevelOuter[2] = outerRight;
        gl_TessLevelOuter[3] = outerTop;
        gl_TessLevelInner[0] = innerHorizontal;
        gl_TessLevelInner[1] = innerVertical;
    }
}

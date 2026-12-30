#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) int viewMode;
    layout(offset=80) vec2 viewportSize;
};
#define PROGRAM_COLOR vec3(0.18, 0.60, 0.92)

layout(location=0) in VertexData
{
    vec3 vertexColor;
} fragmentIn;

layout(location=0) out vec4 color;

void main()
{
    vec3 result = PROGRAM_COLOR;

    if (viewMode == 1)
    {
        result = gl_FrontFacing ? vec3(0.2, 0.85, 0.35) : vec3(0.95, 0.25, 0.15);
    }
    else if (viewMode == 2)
    {
        result = vec3(gl_FragCoord.xy / viewportSize, 0.25);
    }
    else if (viewMode == 3)
    {
        // Visualization only: gl_FragCoord.z remains nonlinear perspective depth.
        float value = clamp((1.0 - gl_FragCoord.z) * 40.0, 0.0, 1.0);
        result = vec3(value);
    }
    else if (viewMode == 4)
    {
        result = fragmentIn.vertexColor;
    }

    color = vec4(result, 1.0);
}

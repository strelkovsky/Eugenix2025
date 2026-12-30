#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) int useInstanceAttribute;
    layout(offset=16) float aspectCorrection;
};


layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
layout(location = 2) in vec2 instanceOffset;

layout(location=0) out vec3 vertexColor;

void projectVertex()
{
    int x = gl_InstanceIndex % 10;
    int y = gl_InstanceIndex / 10;
    vec2 calculatedOffset = (vec2(x, y) - 4.5) * 0.18;
    vec2 offset = useInstanceAttribute != 0 ? instanceOffset : calculatedOffset;
    vec2 point = (position + offset) * vec2(aspectCorrection, 1.0);
    gl_Position = vec4(point, 0.0, 1.0);
    vertexColor = color;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

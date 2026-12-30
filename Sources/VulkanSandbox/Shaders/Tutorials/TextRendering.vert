#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec2 viewportSize;
    layout(offset=16) vec3 textColor;
};


layout(location = 0) in vec4 vertex;

layout(location=0) out vec2 uv;
void projectVertex()
{
    vec2 ndc = vertex.xy / viewportSize * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);
    uv = vertex.zw;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

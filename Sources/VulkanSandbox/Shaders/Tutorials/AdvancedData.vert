#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float xOffset;
};


layout(location=0) in vec3 position;
layout(location=1) in vec3 vertexColor;

layout(location=0) out vec3 colorValue;
void projectVertex() { gl_Position=vec4(position.xy+vec2(xOffset,0),position.z,1); colorValue=vertexColor; }

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) vec3 cameraPosition;
    layout(offset=80) int mode;
    layout(offset=96) float ior;
};


layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;

layout(location=0) out vec3 worldPosition;
layout(location=1) out vec3 worldNormal;
void projectVertex() { worldPosition=position; worldNormal=normal; gl_Position=viewProjection*vec4(position,1); }

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

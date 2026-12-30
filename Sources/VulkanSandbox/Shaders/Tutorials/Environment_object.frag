#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) vec3 cameraPosition;
    layout(offset=80) int mode;
    layout(offset=96) float ior;
};


layout(location=0) in vec3 worldPosition;
layout(location=1) in vec3 worldNormal;
layout(binding=5) uniform samplerCube environment;

layout(location=0) out vec4 color;
void main() {
    vec3 I=normalize(worldPosition-cameraPosition), N=normalize(worldNormal);
    vec3 direction=mode==0 ? reflect(I,N) : refract(I,N,1.0/ior);
    color=vec4(texture(environment,direction).rgb,1);
}

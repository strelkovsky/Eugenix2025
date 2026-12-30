#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) vec3 lightCenter;
    layout(offset=80) vec2 lightSize;
    layout(offset=96) int drawLight;
    layout(offset=112) vec3 cameraPosition;
    layout(offset=128) vec3 lightColor;
    layout(offset=144) vec3 albedo;
    layout(offset=160) float lightIntensity;
    layout(offset=176) float roughness;
    layout(offset=192) float exposure;
    layout(offset=208) int displayMode;
};


layout(location=0) out vec3 worldPosition;
void projectVertex()
{
    const vec2 p[6] = vec2[6](vec2(-1,-1), vec2(1,-1), vec2(1,1), vec2(-1,-1), vec2(1,1), vec2(-1,1));
    vec2 xz = p[gl_VertexIndex] * (drawLight != 0 ? lightSize * 0.5 : vec2(6.0));
    worldPosition = drawLight != 0 ? lightCenter + vec3(xz.x, 0, xz.y) : vec3(xz.x, 0, xz.y);
    gl_Position = viewProjection * vec4(worldPosition, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

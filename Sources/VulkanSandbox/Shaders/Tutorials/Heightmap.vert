#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) float heightScale;
    layout(offset=80) int wireframePass;
};


layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;

layout(location=0) out vec3 worldNormal;

layout(location=1) out float height;
void projectVertex()
{
    vec3 displaced = vec3(position.x, position.y * heightScale, position.z);
    worldNormal = normalize(vec3(normal.x * heightScale, normal.y, normal.z * heightScale));
    height = position.y;
    gl_Position = viewProjection * vec4(displaced, 1.0);
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

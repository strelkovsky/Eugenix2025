#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) int useIndirect;
    layout(offset=80) int directObjectIndex;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) flat in vec3 objectColor;

layout(location=0) out vec4 color;

void main()
{
    vec3 normal = normalize(cross(dFdx(worldPosition), dFdy(worldPosition)));
    vec3 light = normalize(vec3(0.5, 1.0, 0.7));
    float diffuse = abs(dot(normal, light));
    color = vec4(objectColor * (0.32 + 0.68 * diffuse), 1.0);
}

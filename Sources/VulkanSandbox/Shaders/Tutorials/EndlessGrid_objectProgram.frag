#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 model;
    layout(offset=128) vec3 objectColor;
};


layout(location=0) in vec3 worldNormal;

layout(location=0) out vec4 color;

void main()
{
    float diffuse = max(dot(normalize(worldNormal), normalize(vec3(0.4, 1.0, 0.6))), 0.0);
    color = vec4(objectColor * (0.32 + 0.68 * diffuse), 1.0);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 singleWorld;
    layout(offset=128) int instanced;
    layout(offset=144) int singleIndex;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=2) flat in int instanceIndex;

layout(location=0) out vec4 color;
void main() {
    const vec3 palette[4] = vec3[4](vec3(0.30, 0.62, 0.88), vec3(0.90, 0.52, 0.24),
                                      vec3(0.40, 0.75, 0.42), vec3(0.75, 0.46, 0.76));
    vec3 light = normalize(vec3(2.0, 12.0, 8.0) - worldPosition);
    float diffuse = max(dot(normalize(worldNormal), light), 0.0);
    color = vec4(palette[instanceIndex % 4] * (0.25 + 0.75 * diffuse), 1.0);
}

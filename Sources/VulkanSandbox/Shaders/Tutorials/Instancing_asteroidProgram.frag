#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 singleWorld;
    layout(offset=128) int useInstancing;
    layout(offset=144) int singleIndex;
    layout(offset=160) int planet;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=2) flat in int instanceIndex;

layout(location=0) out vec4 color;

void main()
{
    vec3 n = normalize(worldNormal);
    vec3 light = normalize(vec3(0.5, 1.0, 0.7));
    float diffuse = max(dot(n, light), 0.0);
    const vec3 rockColors[4] = vec3[4](
        vec3(0.52, 0.40, 0.29), vec3(0.42, 0.43, 0.45),
        vec3(0.59, 0.49, 0.38), vec3(0.38, 0.33, 0.29)
    );
    vec3 base = planet != 0 ? vec3(0.08, 0.30, 0.65) : rockColors[instanceIndex % 4];
    if (planet != 0)
    {
        float stripe = 0.65 + 0.35 * sin(n.y * 18.0 + n.x * 2.0);
        base *= stripe;
    }
    color = vec4(base * (0.18 + 0.82 * diffuse), 1.0);
}

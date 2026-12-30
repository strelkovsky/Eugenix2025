#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 albedo;
    layout(offset=144) float lightIntensity;
    layout(offset=160) int emissive;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=0) out vec4 color;

void main()
{
    if (emissive != 0)
    {
        color = vec4(albedo * lightIntensity, 1.0);
        return;
    }
    const vec3 positions[3] = vec3[3](vec3(-2.2, 1.5, 1.4), vec3(2.2, 1.7, -1.5), vec3(0.0, 3.2, 0.0));
    const vec3 colors[3] = vec3[3](vec3(1.0, 0.35, 0.18), vec3(0.18, 0.40, 1.0), vec3(1.0, 0.90, 0.68));
    vec3 n = normalize(worldNormal);
    vec3 lighting = vec3(0.025);
    for (int i = 0; i < 3; ++i)
    {
        vec3 delta = positions[i] - worldPosition;
        float distanceSquared = dot(delta, delta);
        float diffuse = max(dot(n, normalize(delta)), 0.0);
        lighting += colors[i] * lightIntensity * diffuse / (1.0 + distanceSquared);
    }
    color = vec4(albedo * lighting, 1.0);
}

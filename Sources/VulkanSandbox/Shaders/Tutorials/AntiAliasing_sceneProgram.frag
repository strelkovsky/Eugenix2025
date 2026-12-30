#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 tint;
    layout(offset=144) int checker;
};


layout(location=0) in vec3 localPosition;

layout(location=1) in vec3 worldNormal;

layout(location=0) out vec4 color;

void main()
{
    vec3 n = normalize(worldNormal);
    float light = 0.30 + 0.70 * max(dot(n, normalize(vec3(0.5, 0.8, 1.0))), 0.0);
    vec3 result = tint * light;
    if (checker != 0)
    {
        // High-frequency shader detail demonstrates a limit of ordinary MSAA.
        float pattern = mod(floor(localPosition.x * 36.0) + floor(localPosition.y * 36.0), 2.0);
        result *= mix(0.18, 1.0, pattern);
    }
    color = vec4(result, 1.0);
}

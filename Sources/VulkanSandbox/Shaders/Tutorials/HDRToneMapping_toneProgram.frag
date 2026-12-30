#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) int method;
    layout(offset=16) float exposure;
    layout(offset=32) int splitView;
    layout(offset=48) int encodeSRGB;
    layout(offset=64) float screenWidth;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D hdrImage;
layout(std430, binding = 2) readonly buffer Average { float averageLuminance; };

layout(location=0) out vec4 color;

vec3 linearToSRGB(vec3 value)
{
    vec3 low = value * 12.92;
    vec3 high = 1.055 * pow(max(value, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055;
    return mix(high, low, lessThanEqual(value, vec3(0.0031308)));
}

void main()
{
    vec3 hdr = max(texture(hdrImage, uv).rgb, vec3(0.0));
    bool clampSide = splitView != 0 && gl_FragCoord.x < screenWidth * 0.5;
    vec3 mapped;
    if (method == 0 || clampSide)
    {
        mapped = clamp(hdr * exposure, 0.0, 1.0);
    }
    else if (method == 1)
    {
        vec3 value = hdr * exposure;
        mapped = value / (1.0 + value);
    }
    else if (method == 2)
    {
        mapped = 1.0 - exp(-hdr * exposure);
    }
    else
    {
        float automaticExposure = clamp(0.18 / max(averageLuminance, 0.0001), 0.01, 20.0);
        mapped = 1.0 - exp(-hdr * exposure * automaticExposure);
    }
    if (encodeSRGB != 0)
    {
        mapped = linearToSRGB(mapped);
    }
    if (splitView != 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        mapped = vec3(1.0);
    }
    color = vec4(mapped, 1.0);
}

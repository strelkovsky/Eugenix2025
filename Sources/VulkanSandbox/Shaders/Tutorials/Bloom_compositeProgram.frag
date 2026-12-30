#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float exposure;
    layout(offset=16) float strength;
    layout(offset=32) float screenWidth;
    layout(offset=48) int enabled;
    layout(offset=64) int splitView;
    layout(offset=80) int displayMode;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D hdrImage;
layout(binding=6) uniform sampler2D brightImage;
layout(binding=7) uniform sampler2D bloomImage;

layout(location=0) out vec4 color;

vec3 linearToSRGB(vec3 value)
{
    vec3 low = value * 12.92;
    vec3 high = 1.055 * pow(max(value, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055;
    return mix(high, low, lessThanEqual(value, vec3(0.0031308)));
}

void main()
{
    vec3 scene = max(texture(hdrImage, uv).rgb, vec3(0.0));
    vec3 bloom = max(texture(bloomImage, uv).rgb, vec3(0.0));
    bool showBloom = enabled != 0 && (splitView == 0 || gl_FragCoord.x >= screenWidth * 0.5);
    vec3 hdr = scene + (showBloom ? bloom * strength : vec3(0.0));
    if (displayMode == 1) hdr = scene;
    if (displayMode == 2) hdr = max(texture(brightImage, uv).rgb, vec3(0.0));
    if (displayMode == 3) hdr = bloom;
    vec3 mapped = vec3(1.0) - exp(-hdr * exposure);
    if (splitView != 0 && displayMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        mapped = vec3(1.0);
    }
    color = vec4(linearToSRGB(mapped), 1.0);
}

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
layout(binding=6) uniform sampler2D bloomImage;

layout(location=0) out vec4 color;
vec3 linearToSRGB(vec3 value)
{
    return mix(1.055 * pow(max(value, vec3(0)), vec3(1.0 / 2.4)) - 0.055,
               value * 12.92, lessThanEqual(value, vec3(0.0031308)));
}
void main()
{
    vec3 scene = max(texture(hdrImage, uv).rgb, vec3(0));
    vec3 bloom = max(texture(bloomImage, uv).rgb / 5.0, vec3(0));
    bool showBloom = enabled != 0 && (splitView == 0 || gl_FragCoord.x >= screenWidth * 0.5);
    vec3 hdr = showBloom ? mix(scene, bloom, strength) : scene;
    if (displayMode == 1) hdr = scene;
    if (displayMode == 2) hdr = bloom;
    vec3 mapped = vec3(1.0) - exp(-hdr * exposure);
    if (splitView != 0 && displayMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) mapped = vec3(1);
    color = vec4(linearToSRGB(mapped), 1.0);
}

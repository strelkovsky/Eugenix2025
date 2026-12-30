#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) int viewMode;
    layout(offset=16) int hasMSAA;
    layout(offset=32) float screenWidth;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D singleImage;
layout(binding=6) uniform sampler2D resolvedImage;

layout(location=0) out vec4 color;

vec3 linearToSRGB(vec3 value)
{
    vec3 low = value * 12.92;
    vec3 high = 1.055 * pow(max(value, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055;
    return mix(high, low, lessThanEqual(value, vec3(0.0031308)));
}

void main()
{
    vec3 singleColor = texture(singleImage, uv).rgb;
    vec3 multiColor = texture(resolvedImage, uv).rgb;
    vec3 result = singleColor;
    if (hasMSAA != 0 && (viewMode == 2 || (viewMode == 0 && gl_FragCoord.x >= screenWidth * 0.5)))
    {
        result = multiColor;
    }
    if (viewMode == 3 && hasMSAA != 0)
    {
        result = clamp(abs(singleColor - multiColor) * 5.0, 0.0, 1.0);
    }
    if (viewMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    color = vec4(linearToSRGB(result), 1.0);
}

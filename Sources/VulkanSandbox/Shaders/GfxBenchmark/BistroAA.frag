#version 460
#include "BistroToneMap.glsl"

layout(push_constant) uniform Display
{
    mat4 model;
    vec4 tint;
    vec4 params; // Positive exposure selects HDR history, Y controls sharpening, W selects auto exposure.
};
layout(std430, binding = 2) readonly buffer Exposure { vec4 metering; };
layout(binding = 5) uniform sampler2D source;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

#ifdef COLOR_GRADING
layout(binding = 7) uniform sampler3D gradeLut;
#endif

vec4 displayColor(vec3 rgb)
{
#ifdef COLOR_GRADING
    // Grade once after TAA sharpening or FXAA. The sRGB attachment encodes the result.
    vec3 linear = clamp(rgb, 0.0, 1.0);
    vec3 encoded = sqrt(linear);
    vec3 size = vec3(textureSize(gradeLut, 0));
    vec3 uvw = (encoded * (size - 1.0) + .5) / size;
    vec3 graded = clamp(encoded + textureLod(gradeLut, uvw, 0.0).rgb, 0.0, 1.0);
    return vec4(mix(linear, graded * graded, tint.w), 1);
#else
    return vec4(rgb, 1);
#endif
}

float luminance(vec3 c)
{
    return sqrt(dot(c, vec3(.299, .587, .114)));
}

// Edge-directed antialiasing of the tone-mapped image, with the lesson Y flip.
void main()
{
    vec2 st = vec2(uv.x, 1.0 - uv.y);
    vec2 pixel = 1.0 / textureSize(source, 0);
    if (params.z < 0.0)
    {
        color = vec4(texture(source, st).rgb, 1);
        return;
    }
    if (params.z > 0.0)
    {
        // Direction of travel on screen (red right, green up), brightness = speed.
        vec4 v = texelFetch(source, ivec2(st * textureSize(source, 0)), 0);
        vec2 delta = -v.xy;
        float speed = length(delta);
        vec2 dir = delta / max(.001, speed);
        vec3 hue = .5 + .5 * vec3(dir.x, dir.y, -dir.x);
        color = vec4(v.w < 0.0 ? vec3(1, 0, 1) : hue * min(speed / 12.0, 1.0), 1);
        return;
    }
    vec3 center = texture(source, st).rgb;
    if (params.x > 0.0)
    {
        // Sharpen only for display. Never feed sharpened detail back into history.
        float exposure = params.w > 0.0 ? metering.x : params.x;
        vec3 rgb = toneMap(center, st, exposure);
        if (params.y > 0.0)
        {
            vec3 a = toneMap(textureOffset(source, st, ivec2(1, 0)).rgb, st, exposure);
            vec3 b = toneMap(textureOffset(source, st, ivec2(-1, 0)).rgb, st, exposure);
            vec3 c = toneMap(textureOffset(source, st, ivec2(0, 1)).rgb, st, exposure);
            vec3 d = toneMap(textureOffset(source, st, ivec2(0, -1)).rgb, st, exposure);
            vec3 detail = rgb - .25 * (a + b + c + d);
            rgb += params.y * clamp(detail, -.075, .075);
        }
        color = displayColor(max(rgb, vec3(0)));
        return;
    }
    float m = luminance(center);
    float a = luminance(textureOffset(source, st, ivec2(-1, -1)).rgb);
    float b = luminance(textureOffset(source, st, ivec2( 1, -1)).rgb);
    float c = luminance(textureOffset(source, st, ivec2(-1,  1)).rgb);
    float d = luminance(textureOffset(source, st, ivec2( 1,  1)).rgb);
    float low = min(m, min(min(a,b), min(c,d)));
    float high = max(m, max(max(a,b), max(c,d)));
    if (high - low < max(.045, high * .12))
    {
        color = displayColor(center);
        return;
    }

    vec2 dir = vec2(c + d - a - b, a + c - b - d);
    float limit = min(abs(dir.x), abs(dir.y)) + max(.008, (a + b + c + d) * .03125);
    dir = clamp(dir / limit, -7.0, 7.0) * pixel;
    vec3 inner = .5 * (textureLod(source, st - dir / 6.0, 0).rgb +
                       textureLod(source, st + dir / 6.0, 0).rgb);
    vec3 outer = .5 * inner + .25 * (textureLod(source, st - dir * .5, 0).rgb +
                                     textureLod(source, st + dir * .5, 0).rgb);
    float lum = luminance(outer);
    color = displayColor(lum < low || lum > high ? inner : outer);
}

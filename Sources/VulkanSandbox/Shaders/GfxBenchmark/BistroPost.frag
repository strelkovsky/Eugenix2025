#version 460
#include "Bistro.glsl"

layout(binding = 5) uniform sampler2D source;
layout(binding = 6) uniform sampler2D depthMap;
layout(binding = 7) uniform sampler2D air;
layout(binding = 8) uniform sampler2D nearGlow;
layout(binding = 9) uniform sampler2D midGlow;
layout(binding = 10) uniform sampler2D farGlow;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

vec3 film(vec3 x)
{
    return clamp(x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14), 0.0, 1.0);
}

void main()
{
    // Keep diagnostic colors independent of exposure, bloom, lighting and sky.
    if (settings.w != 0.0)
    {
        vec4 sampleValue = texelFetch(source, ivec2(gl_FragCoord.xy), 0);
        vec3 value = settings.w == 3.0 ? vec3(sampleValue.a) : sampleValue.rgb;
        color = vec4(settings.w == 2.0 ? value * value : value, 1);
        return;
    }

    float z = texture(depthMap, uv).r;
    vec3 ray = worldPosition(uv, z) - eye.xyz;
    float dist = length(ray);
    ray /= dist;
    // Bilateral reconstruction keeps half-resolution AO off nearby silhouettes.
    vec3 fx = vec3(0);
    vec2 pixel = 1.0 / textureSize(air, 0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
            vec3 tap = texture(air, uv + vec2(x,y) * pixel).rgb;
            float w = float((2 - abs(x)) * (2 - abs(y))) / (1.0 + 5.0 * abs(dist - tap.b));
            fx += vec3(tap.rg, 1) * w;
        }
    fx.xy /= fx.z;
    vec3 c = texture(source, uv).rgb * fx.r;
    float glow = pow(max(dot(ray, sun.xyz), 0.0), 8.0);
    c = mix(c, vec3(.70, .83, 1.0), 1.0 - exp(-max(dist - 7.0, 0.0) * settings.z * .00145));
    c += vec3(1, .73, .37) * fx.g * (.0023 + .024 * glow) * settings.z;
    if (z >= 1.0)
        c = sky(ray);
    vec3 bloom = texture(nearGlow, uv).rgb + texture(midGlow, uv).rgb + texture(farGlow, uv).rgb;
    c += bloom * settings.y;
    vec2 d = uv - .5;
    c *= settings.x * (1.0 - .72 * dot(d, d));
    vec3 rgb = film(max(c - .009, vec3(0)));
    rgb = mix(vec3(dot(rgb, vec3(.2126, .7152, .0722))), rgb, 1.18);
    color = vec4(max(rgb, vec3(0)), 1);
}

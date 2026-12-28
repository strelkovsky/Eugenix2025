#version 460
#include "Bistro.glsl"
#include "BistroGBuffer.glsl"

layout(binding = 9) uniform sampler2D irradiance;
layout(location = 0) out vec4 result;

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float z = texelFetch(depthMap, pixel, 0).r;
    result = vec4(0);
    if (z >= 1.0)
        return;

#ifdef GLTF_GI_RESOLVE
    vec3 encoded = texelFetch(baseRoughness, pixel, 0).rgb;
    vec3 diffuse = encoded * encoded;
    vec3 geometric = geometricNormal(uvec2(round(texelFetch(surfaceNormals, pixel, 0).zw * 255.0)));
#else
    vec3 base, normal, geometric, emission;
    vec2 rm, flags;
    loadSurface(pixel, base, rm, normal, geometric, emission, flags);
    vec3 diffuse = .96 * base * (1.0 - rm.y) * (1.0 - flags.y);
#endif
    ivec2 full = textureSize(depthMap, 0);
    ivec2 size = textureSize(irradiance, 0);
    float depth = 1.0 / mix(settings.x, settings.y, z);
    vec2 pos = gl_FragCoord.xy * vec2(size) / vec2(full) - .5;
    ivec2 start = ivec2(floor(pos));
    vec2 f = fract(pos);
    vec4 sum = vec4(0);
    for (int y = 0; y < 2; ++y)
    for (int x = 0; x < 2; ++x)
    {
        ivec2 q = clamp(start + ivec2(x, y), ivec2(0), size - 1);
        vec4 tap = texelFetch(irradiance, q, 0);
        ivec2 at = min(ivec2((vec2(q) + .5) * vec2(full) / vec2(size)), full - 1);
        vec3 n = geometricNormal(uvec2(round(texelFetch(surfaceNormals, at, 0).zw * 255.0)));
        float dz = abs(tap.a - depth) / (.02 + .02 * depth);
        float weight = (x == 0 ? 1.0 - f.x : f.x) * (y == 0 ? 1.0 - f.y : f.y);
        weight *= smoothstep(.7, .95, dot(geometric, n)) * (1.0 - smoothstep(.25, 1.0, dz));
        sum += vec4(tap.rgb, 1) * weight;
    }
    vec3 indirect = settings.z * diffuse * sum.rgb / max(sum.a, .15);
    // Additive blending preserves the original HDR alpha. Diagnostic mode replaces the scene.
    result = settings.w > 0.0 ? vec4(1.0 - exp(-40.0 * indirect), 1) : vec4(indirect, 0);
}

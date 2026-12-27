#version 460
#include "Bistro.glsl"
#include "BistroGBuffer.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(binding = 9) uniform sampler2D visibilityMap;

// Cross-bilateral reconstruction. Missing thin surfaces stay unoccluded
// instead of inheriting visibility from a different depth layer.
float visibility(ivec2 pixel)
{
    float z = texelFetch(depthMap, pixel, 0).r;
    if (z >= 1.0)
        return 1.0;

    vec4 world = inverseVP * vec4(uv * 2.0 - 1.0, z, 1.0);
    float depth = 1.0 / world.w;
    uvec2 high = uvec2(round(texelFetch(surfaceNormals, pixel, 0).zw * 255.0));
    vec3 n = geometricNormal(high);
    ivec2 size = textureSize(visibilityMap, 0);
    vec2 position = uv * vec2(size);
    float sum = 0.0, weights = 0.0;
    for (int y = -1; y <= 1; ++y)
    for (int x = -1; x <= 1; ++x)
    {
        ivec2 at = ivec2(position) + ivec2(x, y);
        if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, size)))
            continue;
        vec4 tap = texelFetch(visibilityMap, at, 0);
        if (tap.y <= 0.0)
            continue;
        vec2 delta = position - (vec2(at) + .5);
        float dz = abs(tap.y - depth) / (.006 + .012 * depth);
        float w = exp2(-dot(delta, delta) - dz * dz);
        w *= smoothstep(.75, .97, dot(n, octDecode(tap.zw)));
        sum += w * tap.x;
        weights += w;
    }
    return weights > .001 ? clamp(sum / weights, 0.0, 1.0) : 1.0;
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    float ao = mix(1.0, visibility(pixel), settings.x);
    // Negative additive blend over the opaque HDR target. Preserve coverage.
    color = settings.y > 0.0 ? vec4(vec3(ao), 1.0) :
                              vec4((ao - 1.0) * texelFetch(baseRoughness, pixel, 0).rgb, 0.0);
}

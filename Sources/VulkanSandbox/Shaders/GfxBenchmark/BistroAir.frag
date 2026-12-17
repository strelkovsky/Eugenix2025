#version 460
#include "Bistro.glsl"

layout(binding = 5) uniform sampler2D depthMap;
layout(binding = 6) uniform sampler2D shadowMap;
layout(binding = 7) uniform sampler2D occlusion;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 effects;

float ao(vec3 p, float distanceToEye, float noise)
{
    vec2 pixel = 1.0 / textureSize(depthMap, 0);
    vec3 n = normalize(cross(dFdx(p), dFdy(p)));
    float sum = 0.0;
    float angle = noise * 6.283185;
    vec2 dir = vec2(cos(angle), sin(angle));
    for (int i = 0; i < 16; ++i)
    {
        float radius = (i + 1.0) * min(6.0, 32.0 / distanceToEye);
        vec2 st = uv + pixel * dir * max(2.0, radius);
        vec3 delta = worldPosition(st, texture(depthMap, st).r) - p;
        float len = max(.001, length(delta));
        sum += max(dot(n, delta) / len - .12, 0.0) * max(0.0, 1.0 - len / 1.3);
        dir = mat2(-.73737, .67549, -.67549, -.73737) * dir;
    }
    return clamp(1.0 - sum * .19, .32, 1.0);
}

void main()
{
    float z = texture(depthMap, uv).r;
    vec3 p = worldPosition(uv, z);
    vec3 ray = p - eye.xyz;
    float dist = length(ray);
    float noise = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
    float ambient = settings.w > 0.0 ? texelFetch(occlusion, ivec2(gl_FragCoord.xy), 0).r
                                     : ao(p, dist, noise);
    float path = min(dist, 60.0);
    vec3 start = (lightVP * eye).xyz;
    vec3 stepSize = (lightVP * vec4(ray * (path / (dist * 24.0)), 0)).xyz;
    float lit = 0.0;
    for (int i = 0; i < 24; ++i)
    {
        vec3 s = start + stepSize * (float(i) + noise);
        lit += step(s.z, texture(shadowMap, s.xy * .5 + .5).r);
    }
    effects = vec4(ambient, lit * path / 24.0, dist, 1);
}

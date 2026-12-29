#version 460
#define GLTF_MATERIAL
#include "Bistro.glsl"

layout(push_constant) uniform Particles
{
    mat4 unused;
    vec4 matter;
} pc;

layout(location = 0) out vec2 disk;
layout(location = 1) flat out vec3 center;
layout(location = 2) flat out float strength;

vec4 grainRandom(uint id)
{
    uvec4 h = id * 4u + uvec4(0, 1, 2, 3);
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return vec4(h >> 8) / 16777216.0;
}

void main()
{
    const vec2 corners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(-1, 1),
                                  vec2(-1, 1), vec2(1, -1), vec2(1, 1));
    disk = corners[gl_VertexIndex];
    vec4 seed = grainRandom(uint(gl_InstanceIndex) + 1u);
    float t = pc.matter.y;
    float size = seed.w * seed.w;
    float phase = 6.283185 * seed.y + t * (.45 + seed.x * .35);
    vec3 drift = vec3(.021, -.003 - .008 * size, -.009) * t;
    drift += vec3(.012 * sin(phase), .009 * sin(phase + 5.0 * seed.z), .014 * cos(phase));

    // The eye only selects the nearest periodic copy. Fade before wrapping.
    const float span = 2.4;
    vec3 offset = mod(seed.xyz * span + drift - eye + .5 * span, span) - .5 * span;
    center = eye + offset;
    float distanceToEye = length(offset);
    vec4 clip = vp * vec4(center, 1);
    float depth = terrainWater.x - center.y;
    if (clip.w <= .01 || depth <= 0.0 || distanceToEye >= 1.18)
    {
        gl_Position = vec4(2, 2, 2, 1);
        return;
    }

    float radius = mix(.00055, .0022, size);
    float focal = .5 * length(transpose(vp)[1].xyz) / pc.matter.w;
    float pixels = radius * focal / clip.w;
    float width = clamp(pixels, 1.15, 8.0);
    strength = smoothstep(.025, .085, distanceToEye) * (1.0 - smoothstep(.82, 1.18, distanceToEye));
    strength *= smoothstep(0.0, .009, depth) * min(1.0, pixels * pixels / (width * width));
    strength *= mix(.24, .95, size);
    clip.xy += disk * (2.0 * width * clip.w) * pc.matter.zw;
    clip.z = .5 * (clip.z + clip.w);
    gl_Position = clip;
}

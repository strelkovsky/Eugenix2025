#version 460
#define GLTF_MATERIAL
#include "Bistro.glsl"

layout(push_constant) uniform Splash
{
    mat4 unused;
    vec4 viewport; // Pixel size, temporal jitter.
} pc;

layout(location = 0) out vec2 disk;
layout(location = 1) flat out float strength;

vec3 randomSplash(uint id)
{
    uvec3 h = id * 3u + uvec3(1, 2, 3);
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return vec3(h >> 8) / 16777216.0;
}

void main()
{
    const vec2 corners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(-1, 1),
                                  vec2(-1, 1), vec2(1, -1), vec2(1, 1));
    disk = corners[gl_VertexIndex];
    const uint count = 128u;
    vec4 hit = impacts[uint(gl_InstanceIndex) / count];
    uint id = uint(gl_InstanceIndex) % count;
    // The slot changes when older impacts expire. Seed by position instead.
    vec3 seed = randomSplash(id + floatBitsToUint(hit.x) + 31u * floatBitsToUint(hit.y));
    float angle = 6.2831853 * seed.x;
    vec2 radial = vec2(cos(angle), sin(angle));
    float speed = sqrt(hit.w);
    vec3 velocity = vec3(radial.x, 0, radial.y) * (.22 + .59 * seed.y) * speed;
    velocity.y = (.75 + 1.55 * seed.z) * speed;
    float t = hit.z - .042 * seed.y;
    vec3 point = vec3(hit.x, terrainWater.x, hit.y) + velocity * t;
    point.y -= 4.905 * t * t;
    vec4 clip = vp * vec4(point, 1);
    float h = point.y - terrainWater.x;
    strength = 0.0;
    if (t <= 0.0 || h <= 0.0 || clip.w <= .025)
    {
        gl_Position = vec4(2, 2, 2, 1);
        return;
    }

    velocity.y -= 9.81 * t;
    vec4 tangent = vp * vec4(velocity, 0);
    vec2 travel = (tangent.xy * clip.w - clip.xy * tangent.w) / pc.viewport.xy;
    vec2 along = length(travel) > .001 ? normalize(travel) : vec2(0, 1);
    float radius = (.0015 + .0036 * (1.0 - seed.z)) * speed;
    float pixels = .5 * radius * length(transpose(vp)[1].xyz) / (pc.viewport.y * clip.w);
    float width = clamp(pixels, .8, 8.0);
    vec2 quad = vec2(along.y, -along.x) * disk.x + along * disk.y * (1.0 + .62 * length(velocity));
    clip.xy += quad * (width * 2.0 * pc.viewport.xy * clip.w);
    clip.z = .5 * (clip.z + clip.w);
    gl_Position = clip;
    strength = smoothstep(.0, .018, h) * smoothstep(.025, .16, clip.w) *
               min(pixels * pixels, 1.0) * waterResponse.z;
}

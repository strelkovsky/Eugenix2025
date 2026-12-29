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
    // A single instanced draw contains directed engine mist followed by
    // the existing radial splashes. Neither consumes slots from the other.
    uint index = uint(gl_InstanceIndex);
    uint mist = 32u * uint(washSettings.w);
    bool engine = index < mist;
    uint id = engine ? index % 32u : (index - mist) % 128u;
    vec4 hit;
    if (engine)
        hit = wash[index / 32u].source;
    else
        hit = impacts[(index - mist) / 128u];
    vec3 seed = randomSplash(id + floatBitsToUint(hit.x) + 31u * floatBitsToUint(hit.y));
    float speed = sqrt(hit.w);
    vec3 velocity;
    float gain = 1.0;
    float t = hit.z - .042 * seed.y;
    if (engine)
    {
        vec4 jet = wash[index / 32u].jet;
        vec2 side = vec2(jet.y, -jet.x);
        // Fling more water towards the outside of a hard turn.
        float lateral = 2.0 * seed.x - 1.0 - jet.w;
        float corner = abs(jet.w);
        vec2 horizontal = jet.xy * (.42 + .48 * seed.y) + side * lateral * (.22 + .34 * corner);
        velocity = vec3(horizontal.x, (.38 + .72 * seed.z) * (1.0 + .5 * corner), horizontal.y) * speed;
        hit.xy += side * lateral * jet.z;
        gain = washSettings.z * (.46 + .50 * corner);
    }
    else
    {
        float angle = 6.2831853 * seed.x;
        vec2 radial = vec2(cos(angle), sin(angle));
        velocity = vec3(radial.x, 0, radial.y) * (.22 + .59 * seed.y) * speed;
        velocity.y = (.75 + 1.55 * seed.z) * speed;
    }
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
               min(pixels * pixels, 1.0) * waterResponse.z * gain;
}

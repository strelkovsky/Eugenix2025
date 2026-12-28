#version 460
#include "Bistro.glsl"

layout(location = 0) out vec3 world;
layout(location = 1) out vec2 streak;
layout(location = 2) flat out float strength;

float random01(uint seed)
{
    seed ^= seed >> 16;
    seed *= 0x7feb352du;
    seed ^= seed >> 15;
    seed *= 0x846ca68bu;
    seed ^= seed >> 16;
    return float(seed >> 8) / 16777216.0;
}

void main()
{
    const vec2 corners[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(-1, 1),
                                  vec2(-1, 1), vec2(1, -1), vec2(1, 1));
    streak = corners[gl_VertexIndex];
    uint id = uint(gl_InstanceIndex) * 4u;
    // A zero scale preserves the original Bistro volume and trajectories.
    float unit = settings.z > 0.0 ? settings.z : 1.0;
    vec3 camera = eye.xyz / unit;
    float speed = mix(6.5, 10.5, random01(id + 3u));
    float y = mod(24.0 * random01(id + 2u) - weather.z * speed - camera.y + 12.0, 24.0) - 12.0 + camera.y;
    // Keep each trajectory stationary in the rain projection. Recycle the
    // surrounding volume beyond the fade radius as the camera travels.
    vec2 drift = -vec2(rainVP[1].x, rainVP[1].y) / rainVP[0].x;
    vec2 xz = 40.0 * vec2(random01(id), random01(id + 1u)) + drift * y;
    xz = mod(xz - camera.xz + 20.0, 40.0) - 20.0 + camera.xz;
    vec3 center = vec3(xz.x, y, xz.y);
    vec3 velocity = -speed * vec3(drift.x, 1, drift.y);
    float dist = distance(center, camera);
    strength = smoothstep(.55, 1.6, dist) * (1.0 - smoothstep(9.0, 18.0, dist));
    world = unit * (center + velocity * (.011 * streak.y));
    vec4 clip = vp * vec4(world, 1);
    vec4 delta = vp * vec4(velocity, 0);
    vec2 line = (delta.xy * clip.w - clip.xy * delta.w) * settings.xy;
    vec2 side = vec2(-line.y, line.x) / max(length(line), .001);
    float width = clamp(2.3 / max(dist, .1), .72, 1.4);
    clip.xy += side * (streak.x * width * 2.0 * clip.w) / settings.xy;
    clip.z = .5 * (clip.z + clip.w);
    gl_Position = clip;
}

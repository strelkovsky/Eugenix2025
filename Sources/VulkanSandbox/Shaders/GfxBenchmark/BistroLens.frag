#version 460

layout(std140, binding = 0) uniform Lens
{
    vec4 params; // Streak strength, ghost strength, exposure (zero for automatic), aspect.
};
layout(std430, binding = 2) readonly buffer Exposure { vec4 metering; };
layout(binding = 5) uniform sampler2D highlights;
layout(binding = 6) uniform sampler2D diffuseGlow;
layout(binding = 7) uniform sampler2D wideGlow;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

// Reject broad bright surfaces and fade at the screen boundary to avoid clamped streaks.
vec3 emitter(sampler2D fine, sampler2D coarse, vec2 st, float exposure)
{
    vec2 edge = min(st, 1.0 - st);
    float fade = smoothstep(0.0, .025, min(edge.x, edge.y));
    vec3 light = max(textureLod(fine, st, 0).rgb - textureLod(coarse, st, 0).rgb, vec3(0));
    float peak = max(light.r, max(light.g, light.b)) * exposure;
    return light * (fade * smoothstep(.3, 1.4, peak));
}

// Downsampled highlights suppress small, sharply mirrored replicas of the string lights.
vec3 ghost(vec2 st, float exposure)
{
    return emitter(diffuseGlow, wideGlow, st, exposure);
}

void main()
{
    float exposure = params.z > 0.0 ? params.z : metering.x;
    vec3 streak = vec3(0);
    for (int i = 1; i <= 16; ++i)
    {
        float t = float(i) / 16.0;
        vec2 shift = vec2(t * .055 / params.w, 0);
        vec3 pair = emitter(highlights, diffuseGlow, uv + shift, exposure) +
                    emitter(highlights, diffuseGlow, uv - shift, exposure);
        streak += pair * (1.0 - t * .8);
    }
    streak *= vec3(.55, .8, 1.0) / 18.4;

    // Internal reflections on the optical axis. Measure the halo radius in image heights.
    vec2 aspect = vec2(params.w, 1.0);
    vec2 axis = (uv - .5) * aspect;
    float radius = length(axis);
    vec2 radial = axis / max(radius, .0001);
    vec3 ghosts = ghost(.5 - 1.45 * axis / aspect, exposure) * vec3(.40, .65, .52);
    ghosts += ghost(.5 - 2.7 * axis / aspect, exposure) * vec3(.38, .48, .85);
    ghosts += ghost(.5 + 1.85 * axis / aspect, exposure) * vec3(.68, .38, .18);
    vec2 halo = .5 + (axis - .36 * radial) / aspect;
    ghosts += ghost(halo, exposure) * .32 * smoothstep(.02, .10, radius);
    color = vec4(streak * params.x + ghosts * params.y, 1);
}

#version 460
#include "Bistro.glsl"
#include "BistroLights.glsl"
#include "BistroFog.glsl"
#include "BistroLocalShadows.glsl"

layout(std430, binding = 2) readonly buffer Exposure { vec4 metering; };
layout(binding = 5) uniform sampler2D source;
layout(binding = 6) uniform sampler2D depthMap;
layout(binding = 7) uniform sampler2D air;
layout(binding = 8) uniform sampler2D nearGlow;
layout(binding = 9) uniform sampler2D midGlow;
layout(binding = 10) uniform sampler2D farGlow;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

#ifdef GTAO_POST
#include "BistroGBuffer.glsl"
#include "BistroAmbient.glsl"
layout(binding = 11) uniform samplerCube irradiance;

// Recover only the diffuse indirect term already present in HDR. Keep the
// direct lights, emissive signs and the SSR/probe blend at their original energy.
vec3 diffuseAmbient(ivec2 pixel, vec3 v)
{
    vec3 base, n, g, emissive;
    vec2 rm, flags;
    loadSurface(pixel, base, rm, n, g, emissive, flags);
    vec3 f0 = materialF0(base, rm.y, flags.y);
    float nv = clamp(dot(n, v), .001, 1.0);
    float rough = clamp(rm.x, .1, 1.0);
    vec3 response = positionStep.w > 0.0 ? specularResponse(surfaces[3], f0, nv, rough)
                                         : environmentBRDF(f0, rough, nv);
    vec3 ambient = positionStep.w > 0.0 ? positionStep.w * textureLod(irradiance, n, 0.0).rgb : diffuseSky(n);
    return (1.0 - response) * base * (1.0 - rm.y) * ambient;
}
#endif

#include "BistroToneMap.glsl"

void main()
{
    // Keep diagnostic colors independent of exposure, bloom, lighting and sky.
    if (settings.w > 0.0 && settings.w < 4.0)
    {
        vec4 sampleValue = texelFetch(source, ivec2(gl_FragCoord.xy), 0);
        vec3 value = settings.w == 3.0 ? vec3(sampleValue.a) : sampleValue.rgb;
        color = vec4(settings.w == 2.0 ? value * value : value, 1);
        return;
    }

    float z = texture(depthMap, uv).r;
    if (settings.w == 8.0)
    {
        // In this view binding 8 holds the atlas instead of bloom.
        vec3 world = worldPosition(uv, z);
        vec3 tint = vec3(.015);
        for (int i = 0; i < lampCount(); ++i)
        {
            vec3 ray = world - lamps[i].xyz;
            float weight = 1.0 - dot(ray, ray) / lampRadius2(i);
            if (weight <= 0.0)
                continue;
            float lit = lampVisibility(nearGlow, i, ray, 0.0, true);
            tint += weight * mix(vec3(.05, .2, .95), vec3(1, .52, .08), lit);
        }
        color = vec4(z >= 1.0 ? vec3(0) : tint, 1);
        return;
    }
    if (settings.w == 7.0)
    {
        vec3 weights = cascadeWeights(worldPosition(uv, z));
        vec3 tint = weights.x * vec3(.16, .86, .38) + weights.y * vec3(1, .61, .10)
                  + weights.z * vec3(.18, .45, 1);
        vec3 scene = texture(source, uv).rgb;
        float detail = dot(scene, vec3(.2126, .7152, .0722));
        color = vec4(z >= 1.0 ? vec3(0) : tint * (.35 + .65 * detail / (detail + .3)), 1);
        return;
    }
    vec3 ray = worldPosition(uv, z) - eye.xyz;
    float dist = length(ray);
    ray /= dist;
    // Bilateral reconstruction keeps half-resolution AO off nearby silhouettes.
    vec4 fx = vec4(0);
    vec2 pixel = 1.0 / textureSize(air, 0);
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
        {
#ifndef GTAO_POST
            if (shafts.x == 0.0)
            {
                vec4 tap = texture(air, uv + vec2(x,y) * pixel);
                float w = float((2 - abs(x)) * (2 - abs(y))) / (1.0 + 5.0 * abs(dist - tap.b));
                fx += vec4(tap.rg, 1, tap.a) * w;
                continue;
            }
#endif
            // Test depth before interpolation to keep distant shafts behind silhouettes.
            ivec2 size = textureSize(air, 0);
            ivec2 at = clamp(ivec2(uv * vec2(size)) + ivec2(x, y), ivec2(0), size - 1);
            vec4 tap = texelFetch(air, at, 0);
            vec2 d = uv * vec2(size) - (vec2(at) + .5);
            float dz = abs(dist - tap.b) / (.025 + .012 * dist);
            float w = exp2(-dot(d, d)) / (1.0 + dz * dz);
            fx += vec4(tap.rg, 1, tap.a) * w;
        }
    fx.xyw /= fx.z;
    if (settings.w == 4.0)
    {
        color = vec4(vec3(z >= 1.0 ? 1.0 : fx.r), 1.0);
        return;
    }
#ifdef GTAO_POST
    vec3 c = texture(source, uv).rgb;
    if (z < 1.0 && fx.r < 1.0)
        c = max(c - (1.0 - fx.r) * diffuseAmbient(ivec2(gl_FragCoord.xy), -ray), vec3(0));
#else
    vec3 c = texture(source, uv).rgb * (z >= 1.0 ? 1.0 : fx.r);
#endif
    if (z >= 1.0 && probeFrame.w == 0.0)
        c = sky(ray);
    if (material.y > 0.0)
    {
        // Compute extinction at the actual pixel depth. Reusing the half-size
        // depth here would put the background fog in front of thin silhouettes.
        float tau = opticalDepth(ray, min(dist, fogRange));
        if (shafts.x > 0.0)
            tau += shaftOpticalDepth(shaftPath(ray, dist, z));
        float transmittance = exp(-tau);
        vec3 ambient = night() ? vec3(.018, .031, .056) : vec3(.105, .13, .17);
        float mu = dot(ray, sun.xyz);
        float phase = phaseHG(mu, material.w);
        vec3 sunlight;
        if (shafts.x > 0.0)
        {
            // The air pass has already integrated both blockers. A narrower
            // forward lobe emphasises illuminated shafts without brightening umbrae.
            float forward = phaseHG(mu, min(.84, material.w + .15));
            float lobe = phase + .6 * shafts.x * forward;
            if (z >= 1.0 && probeFrame.w > 0.0)
            {
                // Physical sky already includes clear-air scattering. Remove the
                // obscured portion and limit extra haze near the solar disc.
                float shadow = (1.0 - fx.g) * (1.0 - transmittance);
                float dusk = 1.0 - smoothstep(.1, .52, sun.y);
                c *= 1.0 - min(.5, mix(1.05, 2.0, dusk) * shafts.x * shadow);
                lobe *= mix(.32, 1.65, dusk) / (1.0 + 1.25 * lobe);
            }
            sunlight = solarIrradiance() * fx.g * lobe;
        }
        else
        {
            vec3 midpoint = eye.xyz + ray * (.5 * min(dist, fogRange));
            sunlight = solarIrradiance() * cloudTransmission(midpoint) * fx.g * phase;
        }
        // A thin foreground wire may have no matching half-resolution tap.
        // Suppress lamp radiance from behind it when all bilateral weights are tiny.
        float local = fx.a * smoothstep(.001, .06, fx.z);
        if (night())
            local *= .58;
        vec3 scatter = .9 * ((1.0 - transmittance) * (ambient + sunlight) + lampColor * local);
        if (settings.w >= 5.0)
        {
            // Fixed exposure for comparing scattering and Beer-Lambert transmission.
            color = vec4(settings.w == 5.0 ? 1.0 - exp(-3.0 * scatter) : vec3(transmittance), 1);
            return;
        }
        c = c * transmittance + scatter;
    }
    else if (z < 1.0)
    {
        float glow = pow(max(dot(ray, sun.xyz), 0.0), 8.0);
        vec3 haze = night() ? vec3(.018, .035, .08) : vec3(.70, .83, 1.0);
        c = mix(c, haze, 1.0 - exp(-max(dist - 7.0, 0.0) * settings.z * .00145));
        c += (night() ? vec3(.01, .02, .04) : vec3(1, .73, .37)) * fx.g * (.0023 + .024 * glow) * settings.z;
    }
    if (settings.w < 0.0)
    {
        // Reconstruct the last octave at composition. Keep the four-level intensity scale.
        vec3 bloom = mix(texture(nearGlow, uv).rgb, texture(midGlow, uv).rgb, .88);
        c += bloom * (3.0 * settings.y);
        if (settings.w == -2.0)
            c += texture(farGlow, uv).rgb;
    }
    else
    {
        vec3 bloom = texture(nearGlow, uv).rgb + texture(midGlow, uv).rgb + texture(farGlow, uv).rgb;
        c += bloom * settings.y;
    }
    // TAA accumulates linear HDR before exposure, vignette and tone mapping.
    float exposure = material.x < 0.0 ? metering.x : settings.x;
    color = vec4(material.x > 0.0 ? c : toneMap(c, uv, exposure), 1);
}

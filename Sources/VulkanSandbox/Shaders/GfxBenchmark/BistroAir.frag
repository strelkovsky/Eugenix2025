#version 460
#include "Bistro.glsl"
#include "BistroLights.glsl"
#include "BistroFog.glsl"
#include "BistroLocalShadows.glsl"

layout(binding = 8) uniform sampler2D lampAtlas;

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

layout(binding = 9) uniform sampler2D cloudShadow;

float skyVisibility(vec2 st)
{
    return textureLod(cloudShadow, st, 0.0).r;
}

// The extra segment starts beyond the street shadow volume. Integrate the
// moving cloud shadows uniformly in scattered energy, just like the near ray.
float distantVisibility(vec2 start, vec2 delta, float tau, float jitter)
{
    if (shafts.w == 0.0)
        return 1.0;
    const int taps = 32;
    float opacity = 1.0 - exp(-tau);
    // Estimate a broad penumbra on both sides of the plane containing the
    // view and light rays. Accumulate before boosting contrast to keep the
    // signal continuous and avoid outlining buildings or the solar disc.
    vec2 side = vec2(-delta.y, delta.x);
    side *= min(.24, .047 / max(length(side), 1e-6));
    float sum = 0.0, surround = 0.0;
    for (int i = 0; i < taps; ++i)
    {
        float u = (float(i) + jitter) / float(taps);
        float fraction = tau < .001 ? u : -log(1.0 - u * opacity) / tau;
        vec2 st = start + fraction * delta;
        // Fade in ray space, independent of atlas recentring. Leave room
        // for the centre offset (1/8), near path (60 m) and side samples.
        vec2 d = abs(fraction * delta);
        float fade = smoothstep(.22, .28, max(d.x, d.y));
        vec2 shift = side * fraction;
        float adjacent = .5 * (skyVisibility(st + shift) + skyVisibility(st - shift));
        sum += mix(skyVisibility(st), 1.0 - clouds.x, fade);
        surround += mix(adjacent, 1.0 - clouds.x, fade);
    }
    float visibility = sum / float(taps);
    float contrast = (sum - surround) / float(taps);
    return clamp(visibility + 3.5 * shafts.x * contrast, 0.0, 1.0);
}

// Sample uniformly in accumulated scattering rather than world distance.
// Invert 1 - exp(-tau) and then the exponential height integral. A fully lit
// segment has visibility 1, independent of the number of integration steps.
float sunVisibility(vec3 dir, float path, float tau, float jitter, float farPath)
{
    int count = shafts.x > 0.0 ? 48 : 32;
    vec2 st = vec2(0), stepUV = vec2(0);
    if (shafts.w > 0.0)
    {
        mat3x2 basis = cloudLightBasis();
        st = .5 + (basis * (eye.xyz - vec3(clouds.y, 0, clouds.z)) - shafts.yz) / shafts.w;
        stepUV = basis * dir / shafts.w;
    }
    float slope = material.z * (max(0.0, eye.y + dir.y * path) - max(0.0, eye.y));
    float opacity = 1.0 - exp(-tau);
    float densityChange = 1.0 - exp(-slope);
    vec3 start = (lightVP * vec4(eye, 1)).xyz;
    vec3 delta = (lightVP * vec4(dir * path, 0)).xyz;
    float sum = 0.0;
    for (int i = 0; i < count; ++i)
    {
        float u = (float(i) + jitter) / float(count);
        float fraction = tau < .001 ? u : -log(1.0 - u * opacity) / tau;
        float t = abs(slope) < .001 ? fraction : -log(1.0 - fraction * densityChange) / slope;
        vec3 s = start + t * delta;
        // Beyond the orthographic shadow map assume open sky. Do not wrap
        // samples around the opposite side of the street.
        float edge = max(abs(s.x), abs(s.y));
        float visible = 1.0;
        if (edge < 1.0 && s.z > 0.0 && s.z < 1.0)
        {
            float depth = textureLod(shadowMap, globalShadowUV(s.xy * .5 + .5), 0.0).r;
            visible = mix(step(s.z, depth), 1.0, smoothstep(.93, 1.0, edge));
        }
        if (shafts.w > 0.0)
            visible *= skyVisibility(st + stepUV * (path * t));
        sum += visible;
    }
    float nearLight = sum / float(count);
    if (farPath <= 0.0)
        return nearLight;

    float farTau = shaftOpticalDepth(farPath);
    float farLight = distantVisibility(st + stepUV * path, stepUV * farPath, farTau, jitter);
    float farWeight = exp(-tau) * (1.0 - exp(-farTau));
    return (opacity * nearLight + farWeight * farLight) / max(opacity + farWeight, 1e-7);
}

// The street lamps share one spectrum. Integrate a scalar per ray, clipping
// each local integral to the light sphere and the first visible surface.
float lampScatter(vec3 dir, float path)
{
    float sum = 0.0;
    for (int i = 0; i < lampCount(); ++i)
    {
        vec3 toLight = lamps[i].xyz - eye.xyz;
        float center = dot(toLight, dir);
        float h2 = lampRadius2(i) - dot(toLight, toLight) + center * center;
        if (h2 <= 0.0)
            continue;
        float radius = sqrt(h2);
        float first = max(0.0, center - radius);
        float last = min(path, center + radius);
        if (first >= last)
            continue;

        int steps = i >= cafeCount ? 12 : 6;
        float dt = (last - first) / float(steps);
        for (int k = 0; k < steps; ++k)
        {
            float t = first + (float(k) + .5) * dt;
            vec3 delta = toLight - t * dir;
            float d2 = dot(delta, delta);
            float cosine = (center - t) * inversesqrt(max(d2, 1e-6));
            float scatter = extinction(eye.y + dir.y * t) * exp(-opticalDepth(dir, t));
            if (localShadow.x > 0.0)
                scatter *= lampVisibility(lampAtlas, i, -delta, 1.0, false);
            sum += dt * scatter * lampAttenuation(i, d2) * phaseHG(cosine, material.w);
        }
    }
    return sum;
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
    float path = min(dist, fogRange);
    if (material.y > 0.0)
    {
        vec3 dir = ray / dist;
        float tau = opticalDepth(dir, path);
        float visibility = 0.0;
        float local = 0.0;
        float farPath = shafts.x > 0.0 ? shaftPath(dir, dist, z) : 0.0;
        if (tau > 0.0 || shaftOpticalDepth(farPath) > 0.0)
        {
            visibility = sunVisibility(dir, path, tau, fract(noise + material.x), farPath);
            local = lampScatter(dir, path);
        }
        // Keep the receiver distance and AO for joint bilateral upsampling.
        effects = vec4(ambient, visibility, dist, local);
        return;
    }

    vec3 start = (lightVP * vec4(eye, 1)).xyz;
    vec3 stepSize = (lightVP * vec4(ray * (path / (dist * 24.0)), 0)).xyz;
    float lit = 0.0;
    for (int i = 0; i < 24; ++i)
    {
        vec3 s = start + stepSize * (float(i) + noise);
        vec2 st = globalShadowUV(s.xy * .5 + .5);
        if (shadowFilter.w < 1.0)
            st.x = clamp(st.x, 0.0, shadowFilter.w - .5 / float(textureSize(shadowMap, 0).x));
        lit += step(s.z, texture(shadowMap, st).r);
    }
    effects = vec4(ambient, lit * path / 24.0, dist, 1);
}

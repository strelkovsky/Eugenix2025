// Looking up from inside the lake. The mirrored camera sees the bottom.
// The screen-space path reads the unattenuated opaque camera pass.
layout(push_constant) uniform AirCapture
{
    mat4 projection;
    vec4 matter; // Particle density, drift time, underwater shaft strength, reserved.
    vec4 depthParams;
    ivec4 mode;
} air;
layout(binding = 16) uniform sampler2D airColor;
layout(binding = 17) uniform sampler2D airDepth;
layout(binding = 8) uniform sampler2D lakeMirror;
layout(binding = 9) uniform sampler2D mirrorDepth;
#ifdef UNDERWATER_IBL
layout(binding = 10) uniform sampler2D airClouds;
layout(binding = 11) uniform samplerCube airEnvironment;
#endif

float waterDepth(vec2 st)
{
    ivec2 size = textureSize(opaqueDepth, 0);
    ivec2 pixel = clamp(ivec2(st * size), ivec2(0), size - 1);
    float z = texelFetch(opaqueDepth, pixel, 0).r;
    vec4 point = inverseVP * vec4(st * 2.0 - 1.0, z, 1.0);
    return z < 1.0 && point.w > 0.0 ? 1.0 / point.w : 0.0;
}

#define WATER_COLOUR opaqueHDR
#include "BistroWaterTrace.glsl"

// Start at infinity and correct for the displacement from the camera to
// the interface using axial depth in the wider shoreline projection.
vec4 traceShore(vec3 surface, vec3 ray)
{
    vec4 start = air.projection * vec4(surface, 1);
    vec4 stepClip = air.projection * vec4(ray, 0);
    vec4 clip = stepClip;
    vec2 st;
    for (int i = 0; i < 3; ++i)
    {
        if (clip.w <= .001)
            return vec4(0);
        st = waterUV(clip);
        if (any(greaterThanEqual(abs(st - .5), vec2(.5))))
            return vec4(0);
        if (i == 2)
            break;
        float z = texelFetch(airDepth, ivec2(st * textureSize(airDepth, 0)), 0).r;
        float depth = air.depthParams.y / (2.0 * z - 1.0 + air.depthParams.x);
        if (depth <= start.w)
            return vec4(0);
        clip = start + stepClip * ((depth - start.w) / stepClip.w);
    }
    vec4 hit = textureLod(airColor, st, 0.0);
    float fade = 1.0 - smoothstep(.44, .5, max(abs(st.x - .5), abs(st.y - .5)));
    return hit * fade;
}

vec3 airRadiance(vec3 surface, vec3 ray)
{
    vec3 light;
#ifdef UNDERWATER_IBL
    float c = probeFrame.x, s = probeFrame.y;
    vec3 direction = vec3(c * ray.x + s * ray.z, ray.y, c * ray.z - s * ray.x);
    light = textureLod(airEnvironment, direction, 0.0).rgb * positionStep.w;
    if (probeFrame.w > 0.0)
    {
        float disc = 1.0 - smoothstep(.003, .006, length(ray - sun.xyz));
        light += disc * (night() ? vec3(4, 4.6, 5) : solarIrradiance() * 6.0);
    }
    vec4 clip = vp * vec4(ray, 0);
    if (waterOptics.z > 0.0 && clip.w > .001)
    {
        vec2 st = waterUV(clip);
        float edge = 1.0 - smoothstep(.46, .5, max(abs(st.x - .5), abs(st.y - .5)));
        vec4 cloud = textureLod(airClouds, clamp(st, 0.0, 1.0), 0.0);
        light = mix(light, light * cloud.a + cloud.rgb * positionStep.w, edge);
    }
#else
    light = sky(ray);
#endif
    if (air.mode.x != 0)
    {
        vec4 shore = traceShore(surface, ray);
        return shore.rgb + light * (1.0 - shore.a);
    }
    float travel;
    vec4 hit = traceLake(surface, ray, true, travel);
    return mix(light, hit.rgb, hit.a);
}

vec3 bottomRadiance(vec3 surface, vec3 ray)
{
    vec3 deep = night() ? vec3(.002, .008, .012) : vec3(.018, .095, .11);
    if (ray.y >= 0.0 || waterOptics.x <= 0.0)
        return deep;

    float travel;
    vec4 hit;
    if (waterOptics.w > 0.0)
    {
        // Work in the unmirrored capture camera. For a cached frame, estimate
        // travel from its axial depth and project once more from today's eye.
        // Never feed a warped result back into the capture.
        vec4 direction = bottomVP * vec4(ray * vec3(1, -1, 1), 0);
        if (direction.w <= .001)
            return deep;
        vec4 start = bottomVP * vec4(eye, 1);
        vec4 clip = direction;
        vec2 st;
        float edge;
        int corrections = air.mode.y;
        for (int i = 0; i <= corrections; ++i)
        {
            if (clip.w <= .001)
                return deep;
            vec2 ndc = clip.xy / clip.w;
            st = .5 + .5 * vec2(-ndc.x, ndc.y) * waterOptics.w;
            edge = 1.0 - smoothstep(.46, .5, max(abs(st.x - .5), abs(st.y - .5)));
            if (edge <= 0.0)
                return deep;
            ivec2 pixel = ivec2(st * textureSize(mirrorDepth, 0));
            float z = texelFetch(mirrorDepth, pixel, 0).r;
            if (z >= 1.0)
                return deep;
            // Both projections use the same near/far planes. Jitter only
            // affects X and Y, not the conversion from depth to camera W.
            float depth = 1.0 / max((inverseVP * vec4(0, 0, z, 1)).w, 1e-7);
            travel = (depth - start.w) / direction.w;
            clip = start + travel * direction;
        }
        travel = max(travel - distance(surface, eye), 0.0);
        hit = textureLod(lakeMirror, st, 0.0);
        hit.a *= edge;
    }
    else
        hit = traceLake(surface, ray, false, travel);

    // Only the return leg belongs here. The common volume pass below
    // integrates the path between the interface and the eye exactly once.
    vec3 transmittance = exp(-waterExtinction() * travel);
    return mix(deep, hit.rgb, transmittance * (hit.a * waterOptics.x));
}

vec3 underwaterInterface(vec3 surface, vec3 dir, vec3 normal)
{
    // The normal points into the incident medium. An overturned local
    // normal at grazing incidence must not turn a ray back into the sky.
    if (dot(dir, normal) >= 0.0)
        normal = vec3(0, -1, 0);
    float eta = waterLight.z;
    float ci = clamp(-dot(normal, dir), 0.0, 1.0);
    float k = 1.0 - eta * eta * (1.0 - ci * ci);
    if (waterLight.w > 0.0)
        return k <= 0.0 ? vec3(1) : vec3(0);

    vec3 reflected = bottomRadiance(surface, reflect(dir, normal));
    if (k <= 0.0)
        return reflected;

    // Exact unpolarized dielectric Fresnel approaches one at the critical angle.
    float ct = sqrt(k);
    float rs = (eta * ci - ct) / (eta * ci + ct);
    float rp = (ci - eta * ct) / (ci + eta * ct);
    float fresnel = .5 * (rs * rs + rp * rp);
    vec3 transmitted = eta * dir + (eta * ci - ct) * normal;
    vec3 ray = normalize(mix(dir, transmitted, waterOptics.y));
    return mix(airRadiance(surface, ray), reflected, fresnel);
}

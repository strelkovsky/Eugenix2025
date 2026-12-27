#include "BistroCloudDensity.glsl"

// RGB is in-scattered radiance, A is the remaining transmittance.
vec4 traceClouds(vec3 origin, vec3 ray)
{
    if (ray.y <= .025)
        return vec4(0, 0, 0, 1);

    // Integrate along the camera ray, then toward the sun at occupied samples.
    // Offset neighbouring rays to break up horizontal bands at grazing angles.
    // Keep the pattern fixed between frames and in reflection captures.
    float phaseOffset = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
    const int steps = 32;
    origin.xz -= clouds.yz;
    float start = max(0.0, (cloudBase - origin.y) / ray.y);
    float end = (cloudBase + cloudDepth - origin.y) / ray.y;
    if (end <= start)
        return vec4(0, 0, 0, 1);
    float ds = (end - start) / float(steps);
    float mu = clamp(dot(ray, sun.xyz), -1.0, 1.0);
    float phase = .075 + .24 * pow(max(mu, 0.0), 12.0);
    vec3 beam = solarIrradiance() * phase;
    float dusk = 1.0 - smoothstep(.08, .42, sun.y);
    vec3 shade = night() ? vec3(.012, .018, .035) :
                 mix(vec3(.30, .39, .54), vec3(.132, .081, .101), dusk);
    vec3 radiance = vec3(0);
    float transmission = 1.0;
    for (int i = 0; i < steps; ++i)
    {
        vec3 p = origin + ray * (start + (float(i) + mix(.5, phaseOffset, 1.0 - smoothstep(.1, .52, ray.y))) * ds);
        float density = cloudDensity(p, true);
        if (density <= 0.0)
            continue;
        float lightDepth = 42.0 * cloudDensity(p + sun.xyz * 21.0, false)
                         + 80.0 * cloudDensity(p + sun.xyz * 82.0, false)
                         + 138.0 * cloudDensity(p + sun.xyz * 191.0, false);
        float visibility = exp(-clouds.w * (lightDepth + 12.0 * density));
        float height = (p.y - cloudBase) / cloudDepth;
        vec3 source = shade * (.68 + height) + beam * (.07 + visibility);
        float opacity = 1.0 - exp(-clouds.w * density * ds);
        radiance += transmission * source * opacity;
        transmission *= 1.0 - opacity;
        if (transmission < .008)
            break;
    }
    return vec4(radiance, transmission);
}

vec3 cloudLayer(vec3 skyLight, vec3 ray, vec3 disc)
{
    vec4 layer = traceClouds(eye.xyz, ray);
    vec3 radiance = layer.rgb;
    float transmission = layer.a;
    // Aerial perspective softens the transition at the distant horizon.
    float fade = smoothstep(.025, .24, ray.y);
    // The HDR disc is orders of magnitude brighter than diffuse sky. Suppress
    // the residual from terminating the march inside an opaque cloud.
    float discT = transmission * smoothstep(.008, .06, transmission);
    return mix(skyLight, radiance + transmission * skyLight, fade) + discT * disc;
}

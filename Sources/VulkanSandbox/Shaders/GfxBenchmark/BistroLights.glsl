#include "BistroClouds.glsl"

#include "BistroAtmosphere.glsl"

vec3 solarIrradiance()
{
    // The directional light and its shadow maps follow the moon at night.
    if (night())
        return vec3(.165, .265, .44) * (1.0 - .35 * weather.y);
    // Thick cloud cover suppresses the direct beam more than ambient light.
    vec3 daylight = mix(vec3(8.7, 6.75, 4.65), vec3(1.35, 1.22, 1.12), weather.y);
    if (probeFrame.w == 0.0)
        return daylight;
    return attenuatedSun(daylight, sun.y);
}

const vec3 lampColor = vec3(14.0, 5.9, 1.8);

// Same spectrum in surface lighting and volumetrics. Street lamps have
// a larger throw and hang nearly seven metres above the pavement.
float lampPower(int index)
{
    return index >= cafeCount ? 7.5 : 1.0;
}

float lampRadius2(int index)
{
    return lamps[index].w * lamps[index].w;
}

float lampAttenuation(int index, float d2)
{
    float window = max(0.0, 1.0 - d2 / lampRadius2(index));
    return lampPower(index) * window * window / (.4 + d2);
}

#if defined(GLTF_MATERIAL) || defined(GLTF_LOCAL_VOLUME) || defined(GLTF_RAIN)
#define GLTF_LAMP_ATLAS
// Surface and fog samples share the packed light, cone and finite core.
bool localIrradiance(int i, vec3 l, float d2, float radius2, out vec3 incident)
{
    vec4 power = lamps[i + 1];
    vec4 cone = lamps[i + 2];
    float angular = 1.0;
    if (cone.w >= 0.0)
    {
        float cosine = dot(-l, cone.xyz);
        if (cosine <= cone.w)
            return false;
        angular = smoothstep(cone.w, max(cone.w + 1e-6, power.w), cosine);
    }

    // Inverse square with a finite core and a smooth cutoff at the range.
    float ratio = d2 / radius2;
    float window = 1.0 - ratio * ratio;
    incident = power.rgb * (angular * window * window / max(d2, .0025));
    return true;
}
#endif

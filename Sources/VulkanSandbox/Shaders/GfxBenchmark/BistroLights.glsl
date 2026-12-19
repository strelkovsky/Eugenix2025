#include "BistroClouds.glsl"

// Sea-level coefficients in inverse kilometres, scale heights in kilometres.
const vec3 rayleigh = vec3(.005802, .013558, .0331);
const float mieScattering = .003996;
const float mieExtinction = .00444;
const vec2 scaleHeights = vec2(8.0, 1.2);

vec3 solarIrradiance()
{
    // The directional light and its shadow maps follow the moon at night.
    if (night())
        return vec3(.165, .265, .44) * (1.0 - .35 * weather.y);
    // Thick cloud cover suppresses the direct beam more than ambient light.
    vec3 daylight = mix(vec3(8.7, 6.75, 4.65), vec3(1.35, 1.22, 1.12), weather.y);
    if (probeFrame.w == 0.0)
        return daylight;
    // Relative air mass, normalized to the original daytime lighting at sin(elevation) = .781.
    float airMass = 1.0 / (sun.y + .025 * exp(-11.0 * sun.y));
    vec3 vertical = rayleigh * scaleHeights.x + mieExtinction * scaleHeights.y;
    return daylight * exp(-vertical * (airMass - 1.28));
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

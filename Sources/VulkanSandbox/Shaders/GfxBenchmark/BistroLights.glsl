// Light centres at the front door and below the two awnings, in exported world units.
const vec3 lamps[] = vec3[](
    vec3(-2.95, 4.1, -3.58), vec3(-.85, 4.1, 1.25), vec3(-1.76, 4.5, -7.58),
    vec3(-.01, 4.5, -11.65), vec3(2.75, 4.5, 3.45), vec3(7.2, 4.5, 5.21));

// Sea-level coefficients in inverse kilometres, scale heights in kilometres.
const vec3 rayleigh = vec3(.005802, .013558, .0331);
const float mieScattering = .003996;
const float mieExtinction = .00444;
const vec2 scaleHeights = vec2(8.0, 1.2);

vec3 solarIrradiance()
{
    const vec3 daylight = vec3(8.7, 6.75, 4.65);
    if (probeFrame.w == 0.0)
        return daylight;
    // Relative air mass, normalized to the original daytime lighting at sin(elevation) = .781.
    float airMass = 1.0 / (sun.y + .025 * exp(-11.0 * sun.y));
    vec3 vertical = rayleigh * scaleHeights.x + mieExtinction * scaleHeights.y;
    return daylight * exp(-vertical * (airMass - 1.28));
}

const vec3 lampColor = vec3(14.0, 5.9, 1.8);
const float lampRadius2 = 16.0;

float lampAttenuation(float d2)
{
    float window = max(0.0, 1.0 - d2 / lampRadius2);
    return window * window / (.4 + d2);
}

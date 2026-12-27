// Sea-level coefficients in inverse kilometres, scale heights in kilometres.
const vec3 rayleigh = vec3(.005802, .013558, .0331);
const float mieScattering = .003996;
const float mieExtinction = .00444;
const vec2 scaleHeights = vec2(8.0, 1.2);

// Irradiance at the observer, with the same spectral attenuation for
// surface shading, volumetric scattering and the visible solar disc.
vec3 attenuatedSun(vec3 daylight, float elevationSin)
{
    // Relative air mass, normalized to the original daytime lighting at sin(elevation) = .781.
    float airMass = 1.0 / (elevationSin + .025 * exp(-11.0 * elevationSin));
    vec3 vertical = rayleigh * scaleHeights.x + mieExtinction * scaleHeights.y;
    return daylight * exp(-vertical * (airMass - 1.28));
}

// The LUT is mirrored about the solar meridian and has extra samples at
// the horizon. Map the two endpoints to texel centres, including at the poles.
vec3 skyViewRadiance(sampler2D lut, vec3 ray, vec2 sunAxis)
{
    vec2 horizontal = ray.xz / max(length(ray.xz), 1e-6);
    float cosine = clamp(dot(horizontal, sunAxis), -1.0, 1.0);
    vec2 st = vec2(acos(cosine) / 3.14159265, sqrt(max(ray.y, 0.0)));
    vec2 size = vec2(textureSize(lut, 0));
    return textureLod(lut, (st * (size - 1.0) + .5) / size, 0.0).rgb;
}

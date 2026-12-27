// Apply the signed LUT correction after tone mapping and sharpening.
// The sRGB attachment encodes the resulting display-linear color.
vec3 gradeColor(sampler3D gradeLut, vec3 rgb, float strength)
{
    vec3 linear = clamp(rgb, 0.0, 1.0);
    vec3 encoded = sqrt(linear);
    vec3 size = vec3(textureSize(gradeLut, 0));
    vec3 uvw = (encoded * (size - 1.0) + .5) / size;
    vec3 correction = textureLod(gradeLut, uvw, 0.0).rgb;
    if (all(equal(correction, vec3(0))))
        return linear;
    vec3 graded = clamp(encoded + correction, 0.0, 1.0);
    return mix(linear, graded * graded, strength);
}

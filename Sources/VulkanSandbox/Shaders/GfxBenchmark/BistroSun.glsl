vec3 directBRDF(vec3 n, vec3 v, vec3 l, float nv, float alpha2, vec3 f0, vec3 diffuse)
{
    float nl = dot(n, l);
    if (nl <= 0.0)
        return vec3(0);

    vec3 h = v + l;
    h *= inversesqrt(max(dot(h, h), 1e-8));
    float nh = clamp(dot(n, h), 0.0, 1.0);
    float vh = clamp(dot(v, h), 0.0, 1.0);
    float distribution = distributionGGX(nh, alpha2);
    float smith = visibilitySmith(nv, nl, alpha2);
    vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
    return nl * ((1.0 - fresnel) * diffuse / pi + fresnel * distribution * smith);
}

vec3 sunlight(vec3 world, vec3 n, vec3 v, float nv, float alpha2, vec3 f0, vec3 diffuse, vec3 backlight, float lit)
{
    vec3 sunBRDF = directBRDF(n, v, sun.xyz, nv, alpha2, f0, diffuse);
#ifdef GLTF_MATERIAL
    world *= gltfCloudScale;
#endif
    return solarIrradiance() * cloudTransmission(world) * lit * (sunBRDF + backlight);
}

// The street renderer stores only a binary foliage flag in its G-buffer.
vec3 sunlight(vec3 world, vec3 n, vec3 v, float nv, float alpha2, vec3 f0, vec3 diffuse, float foliage, float lit)
{
    float transmission = max(0.0, -dot(n, sun.xyz)) * foliage;
    return sunlight(world, n, v, nv, alpha2, f0, diffuse, transmission * diffuse / pi, lit);
}

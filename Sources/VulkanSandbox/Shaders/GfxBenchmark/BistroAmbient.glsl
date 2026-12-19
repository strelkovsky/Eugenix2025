vec3 materialF0(vec3 base, float metal, float glass)
{
    // A thin window represents both faces of the pane.
    float dielectric = mix(.04, .08 / 1.04, glass);
    return mix(vec3(dielectric), base, metal);
}

// Lazarov's analytic approximation of the split-sum BRDF integral.
vec3 environmentBRDF(vec3 f0, float rough, float nv)
{
    vec4 r = rough * vec4(-1, -.0275, -.572, .022) + vec4(1, .0425, 1.04, -.04);
    float a = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    vec2 scaleBias = vec2(-1.04, 1.04) * a + r.zw;
    return clamp(f0 * scaleBias.x + scaleBias.y, 0.0, 1.0);
}

vec3 specularResponse(sampler2D brdfLut, vec3 f0, float nv, float rough)
{
    vec2 lut = textureLod(brdfLut, vec2(nv, rough), 0.0).rg;
    return clamp(f0 * lut.x + lut.y, 0.0, 1.0);
}

vec3 diffuseSky(vec3 n)
{
    if (night())
        return mix(vec3(.032, .027, .031), vec3(.065, .105, .175), n.y * .5 + .5);
    return mix(vec3(.25, .155, .095), vec3(.32, .51, .81), n.y * .5 + .5);
}

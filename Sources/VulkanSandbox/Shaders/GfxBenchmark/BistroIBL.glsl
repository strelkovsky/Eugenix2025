const float pi = 3.14159265;

// The uncovered part of the street probe contains sky and ground bounce, without a second sun.
vec3 ambientSky(vec3 r)
{
    float height = clamp(r.y, 0.0, 1.0);
    vec3 skyLight = mix(vec3(1.6, 1.75, 1.9), vec3(.08, .31, .76), sqrt(height));
    return mix(vec3(.29, .20, .14), skyLight, smoothstep(-.25, .08, r.y));
}

float distributionGGX(float nh, float alpha2)
{
    float d = (1.0 - nh * nh) + nh * nh * alpha2;
    return alpha2 / (pi * d * d);
}

// Height-correlated Smith visibility including the 1 / (4 NoV NoL) denominator.
float visibilitySmith(float nv, float nl, float alpha2)
{
    float lambdaV = nl * sqrt(mix(nv * nv, 1.0, alpha2));
    float lambdaL = nv * sqrt(mix(nl * nl, 1.0, alpha2));
    return .5 / max(lambdaV + lambdaL, 1e-6);
}

vec2 hammersley(uint index, uint count)
{
    return vec2(float(index) / float(count), float(bitfieldReverse(index)) * exp2(-32.0));
}

vec3 hemisphereDirection(float azimuth, float cosine)
{
    float phi = 2.0 * pi * azimuth;
    return vec3(vec2(cos(phi), sin(phi)) * sqrt(max(1.0 - cosine * cosine, 0.0)), cosine);
}

vec3 sampleGGX(vec2 xi, float alpha2)
{
    float nh = sqrt((1.0 - xi.y) / (1.0 - xi.y + alpha2 * xi.y));
    return hemisphereDirection(xi.x, nh);
}

// Same layer order and increasing T as Math::Cubemap::FaceDirection.
vec3 texelDirection(ivec3 pixel, int size)
{
    vec2 st = (vec2(pixel.xy) + .5) * (2.0 / float(size)) - 1.0;
    vec3 faces[] = vec3[](
        vec3(1, -st.y, -st.x), vec3(-1, -st.y, st.x),
        vec3(st.x, 1, st.y), vec3(st.x, -1, -st.y),
        vec3(st.x, -st.y, 1), vec3(-st.x, -st.y, -1));
    return normalize(faces[pixel.z]);
}

// Rows are lamps, columns follow Math::Cubemap::Faces. Positive viewport
// height maps the face's up vector to increasing texture coordinates.
float lampVisibility(sampler2D atlas, int index, vec3 ray, float nl, bool filtered)
{
    vec3 a = abs(ray);
    float d = max(a.x, max(a.y, a.z));
    float zNear = localShadow.y;
    if (d <= zNear)
        return 1.0;

    vec2 p;
    int face;
    if (d == a.x)
    {
        face = ray.x > 0.0 ? 0 : 1;
        p = vec2(ray.x > 0.0 ? -ray.z : ray.z, -ray.y);
    }
    else if (d == a.y)
    {
        face = ray.y > 0.0 ? 2 : 3;
        p = vec2(ray.x, ray.y > 0.0 ? ray.z : -ray.z);
    }
    else
    {
        face = ray.z > 0.0 ? 4 : 5;
        p = vec2(ray.z > 0.0 ? ray.x : -ray.x, -ray.y);
    }

    // Compare projected Z, not radial distance. Apply bias in metres before projection.
    float radius = lamps[index].w;
    float bias = .004 + d * (1.0 - nl) * 3.0 / localShadow.z;
    float receiver = radius / (radius - zNear) * (1.0 - zNear / max(zNear, d - bias));
    vec2 tile = vec2(face, index) + .5 + .5 * localShadow.w * (p / d);
    ivec2 pixel = ivec2(tile * localShadow.z);
    if (!filtered)
        return step(receiver, texelFetch(atlas, pixel, 0).r);

    float lit = 0.0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
            lit += step(receiver, texelFetch(atlas, pixel + ivec2(i, j), 0).r);
    return lit / 9.0;
}

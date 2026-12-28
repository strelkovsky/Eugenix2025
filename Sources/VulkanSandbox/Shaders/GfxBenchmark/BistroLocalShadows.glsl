// Rows are lamps, columns follow Math::Cubemap::Faces. Positive viewport
// height maps the face's up vector to increasing texture coordinates.
#ifdef GLTF_LAMP_ATLAS
float lampVisibility(sampler2D atlas, int index, vec3 ray, vec3 normal, bool filtered)
#else
float lampVisibility(sampler2D atlas, int index, vec3 ray, float nl, bool filtered)
#endif
{
    vec3 a = abs(ray);
    float d = max(a.x, max(a.y, a.z));
#ifdef GLTF_LAMP_ATLAS
    // Each packed light occupies three vec4s. Spot lights use the first
    // column of their row and a single perspective projection.
    vec2 plane;
    vec4 cone = lamps[3 * index + 2];
    float radius = lamps[3 * index].w;
    if (cone.w >= 0.0)
        d = dot(ray, cone.xyz);
#else
    float radius = lamps[index].w;
#endif
    float zNear = localShadow.y;
    if (d <= zNear)
        return 1.0;

    vec2 p;
    int face;
#ifdef GLTF_LAMP_ATLAS
    if (cone.w >= 0.0)
    {
        vec3 up = abs(cone.y) < .99 ? vec3(0, 1, 0) : vec3(0, 0, 1);
        vec3 right = normalize(cross(cone.xyz, up));
        float cotangent = cone.w * inversesqrt(max(1e-8, 1.0 - cone.w * cone.w));
        up = cross(right, cone.xyz);
        p = vec2(dot(ray, right), dot(ray, up)) * cotangent;
        plane = vec2(dot(normal, right), dot(normal, up)) / cotangent;
        face = 0;
    }
    else
#endif
    if (d == a.x)
    {
        face = ray.x > 0.0 ? 0 : 1;
        p = vec2(ray.x > 0.0 ? -ray.z : ray.z, -ray.y);
#ifdef GLTF_LAMP_ATLAS
        plane = vec2(ray.x > 0.0 ? -normal.z : normal.z, -normal.y);
#endif
    }
    else if (d == a.y)
    {
        face = ray.y > 0.0 ? 2 : 3;
        p = vec2(ray.x, ray.y > 0.0 ? ray.z : -ray.z);
#ifdef GLTF_LAMP_ATLAS
        plane = vec2(normal.x, ray.y > 0.0 ? normal.z : -normal.z);
#endif
    }
    else
    {
        face = ray.z > 0.0 ? 4 : 5;
        p = vec2(ray.z > 0.0 ? ray.x : -ray.x, -ray.y);
#ifdef GLTF_LAMP_ATLAS
        plane = vec2(ray.z > 0.0 ? normal.x : -normal.x, -normal.y);
#endif
    }

    // Compare projected Z, not radial distance. Apply bias in metres before projection.
#ifdef GLTF_LAMP_ATLAS
    // Projected depth is affine on the receiver plane. Evaluate it at
    // each texel centre, limiting the slope for grazing vertex normals.
    float distanceToPlane = max(-dot(normal, ray), .05 * d);
    vec2 slope = plane * (2.0 * zNear * radius /
        ((radius - zNear) * distanceToPlane * localShadow.z * localShadow.w));
    // A volume sample has no receiver plane or self-shadowing.
    float bias = filtered ? .001 + .25 * d / localShadow.z : 0.0;
#else
    float bias = .004 + d * (1.0 - nl) * 3.0 / localShadow.z;
#endif
    float receiver = radius / (radius - zNear) * (1.0 - zNear / max(zNear, d - bias));
    // The two-texel guard band also contains PCF at cube and cone edges.
    vec2 tile = vec2(face, index) + .5 + .5 * localShadow.w * clamp(p / d, -1.0, 1.0);
    ivec2 pixel = ivec2(tile * localShadow.z);
    if (!filtered)
        return step(receiver, texelFetch(atlas, pixel, 0).r);
#ifdef GLTF_LAMP_ATLAS
    receiver += dot(slope, vec2(pixel) + .5 - tile * localShadow.z);
#else
    const vec2 slope = vec2(0);
#endif

    float lit = 0.0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
            lit += step(receiver + dot(slope, vec2(i, j)), texelFetch(atlas, pixel + ivec2(i, j), 0).r);
    return lit / 9.0;
}

// glTF reserves metallic/roughness alpha for linear depth. Bistro uses
// the red channel of the fourth map on non-emissive relief materials.
float reliefDepth(vec2 at)
{
#ifdef GLTF_MATERIAL
    return textureLod(properties, at, 0.0).a;
#else
    return textureLod(emission, at, 0.0).r;
#endif
}

vec2 reliefSize()
{
#ifdef GLTF_MATERIAL
    return vec2(textureSize(properties, 0));
#else
    return vec2(textureSize(emission, 0));
#endif
}

// Depth is zero at the top. Trace back up from the view hit towards the
// directional light. The same signed UV gradients handle mirrored islands.
float parallaxVisibility(vec2 hit, float depth, vec3 n, vec3 t, vec3 bit, float area, float thickness, float fade)
{
    float nl = dot(n, sun.xyz);
    // Bistro passes a toggle. glTF materials also allow intermediate strengths.
    float strength = shafts.x;
    if (strength <= 0.0 || nl <= .02 || depth <= .01)
        return 1.0;

    vec2 ray = vec2(dot(t, sun.xyz), dot(bit, sun.xyz)) * (thickness * depth / (area * nl));
    // Limit both UV travel and ascent at grazing angles, retaining the slope.
    float lengthUV = length(ray);
    float reach = min(1.0, .05 / max(lengthUV, 1e-6));
    float texels = length(ray * reliefSize()) * reach;
    if (texels <= .5)
        return 1.0;

    int steps = int(clamp(ceil(texels), 4.0, 16.0));
    float blockage = 0.0;
    for (int i = 1; i <= steps; ++i)
    {
        float u = reach * float(i) / float(steps);
        float surface = reliefDepth(hit + ray * u);
        float gap = depth * (1.0 - u) - surface;
        // Allow for R8 quantization and soften marginal, distant blockers.
        blockage = max(blockage, smoothstep(.012, .055 + .08 * u, gap));
        if (blockage >= 1.0)
            break;
    }
    float shadow = .88 * fade * smoothstep(.02, .08, nl) * smoothstep(.5, 1.5, texels) * blockage;
    return 1.0 - strength * shadow;
}

// The signed cotangent gradients convert a view ray in metres to UV travel,
// preserving the scale and orientation of mirrored or stretched UV islands.
vec2 parallaxUV(vec3 view, vec3 n, vec3 t, vec3 bit, float area, float footprint, float thickness,
                out float reliefVisibility)
{
    reliefVisibility = 1.0;
    float nv = dot(n, view);
    float fade = smoothstep(.08, .28, nv) * (1.0 - smoothstep(9.0, 22.0, distance(eye, world)));
    fade *= 1.0 - smoothstep(2.0, 6.0, footprint);
    if (fade <= 0.0 || abs(area) < 1e-10)
        return uv;

    vec2 travel = -vec2(dot(t, view), dot(bit, view)) * (thickness / (area * nv));
    travel *= fade * min(1.0, .045 / max(length(travel), 1e-6));
    // Keep the mean surface at the original UV. March from the top of
    // the relief to the first intersection, then interpolate the bracket.
    int count = int(mix(24.0, 8.0, nv));
    float stepSize = 1.0 / float(count);
    vec2 start = uv - .45 * travel;
    float previous = reliefDepth(start);
    for (int i = 1; i <= count; ++i)
    {
        float layer = float(i) * stepSize;
        float delta = reliefDepth(start + travel * layer) - layer;
        if (delta <= 0.0)
        {
            float weight = previous / max(previous - delta, 1e-6);
            float depth = layer - stepSize * (1.0 - weight);
            vec2 hit = start + travel * depth;
            reliefVisibility = parallaxVisibility(hit, depth, n, t, bit, area, thickness, fade);
            return hit;
        }
        previous = delta;
    }
    return start + travel;
}

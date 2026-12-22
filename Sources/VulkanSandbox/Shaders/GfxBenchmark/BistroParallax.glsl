// The fourth map stores depth instead of emission on opaque relief materials.
// The signed cotangent gradients convert a view ray in metres to UV travel,
// preserving the scale and orientation of mirrored or stretched UV islands.
vec2 parallaxUV(vec3 view, vec3 n, vec3 t, vec3 bit, float area, float footprint, float thickness)
{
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
    float previous = textureLod(emission, start, 0.0).r;
    for (int i = 1; i <= count; ++i)
    {
        float layer = float(i) * stepSize;
        float delta = textureLod(emission, start + travel * layer, 0.0).r - layer;
        if (delta <= 0.0)
        {
            float weight = previous / max(previous - delta, 1e-6);
            return start + travel * (layer - stepSize * (1.0 - weight));
        }
        previous = delta;
    }
    return start + travel;
}

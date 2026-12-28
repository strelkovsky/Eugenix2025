vec2 waterUV(vec4 clip)
{
    return .5 * (clip.xy / clip.w + 1.0);
}

// March in world units, projecting the endpoints into the jittered opaque view.
// Only accept the first crossing on the correct side of the water plane.
vec4 traceLake(vec3 origin, vec3 ray, bool above, out float travel)
{
    travel = 0.0;
    vec4 start = vp * vec4(origin, 1.0);
    vec4 stepClip = vp * vec4(ray, 0.0);
    float last = 0.0;
    float distanceAlong = .012;
    for (int i = 0; i < 36; ++i)
    {
        vec4 clip = start + stepClip * distanceAlong;
        if (clip.w <= .001)
            break;
        vec2 st = waterUV(clip);
        if (any(greaterThan(abs(st - .5), vec2(.5))))
            break;
        float z = waterDepth(st);
        if (z > 0.0 && clip.w >= z)
        {
            float lo = last, hi = distanceAlong;
            for (int j = 0; j < 5; ++j)
            {
                float mid = .5 * (lo + hi);
                vec4 test = start + mid * stepClip;
                float sampleZ = waterDepth(waterUV(test));
                if (sampleZ > 0.0 && test.w >= sampleZ)
                    hi = mid;
                else
                    lo = mid;
            }
            clip = start + hi * stepClip;
            st = waterUV(clip);
            z = waterDepth(st);
            // Reject foreground silhouettes and hits on the wrong side of the interface.
            float hitY = eye.y + (origin.y + ray.y * hi - eye.y) * z / clip.w;
            float side = (hitY - terrainWater.x) * (above ? 1.0 : -1.0);
            float thickness = .018 + .012 * clip.w;
            if (side <= 0.0 || clip.w - z > thickness || z <= 0.0)
                break;
            vec2 border = min(st, 1.0 - st);
            float trust = smoothstep(0.0, .04, min(border.x, border.y))
                        * smoothstep(0.0, .018, side)
                        * (1.0 - smoothstep(.3 * thickness, thickness, clip.w - z));
            travel = hi;
            return vec4(textureLod(WATER_COLOUR, st, 0.0).rgb, trust);
        }
        last = distanceAlong;
        distanceAlong = distanceAlong * 1.19 + .017;
        if (!above && distanceAlong > 2.5)
            break;
    }
    return vec4(0);
}

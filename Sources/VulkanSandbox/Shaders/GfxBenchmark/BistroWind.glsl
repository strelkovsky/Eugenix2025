// XY is the horizontal travel direction, Z the amplitude, W the weather clock.
// Evaluate on undeformed world positions so shared vertices, LODs and shadows
// see the same gust front. The full displacement is bounded by 0.13 m per unit.
vec3 windDisplacement(vec3 rest, vec4 field, float flexibility)
{
    float along = dot(rest.xz, field.xy);
    float across = dot(rest.xz, vec2(-field.y, field.x));
    float t = field.w;
    float phase = 1.65 * t - .56 * along;
    float gust = smoothstep(-.8, .9, sin(phase + .34 * sin(.93 * t + .5 * across)));
    float sway = sin(2.9 * t - .81 * along + .53 * rest.y + .31 * across);
    float ripple = sin(7.7 * t - 3.6 * along + 2.8 * rest.y - 1.7 * across);
    float flutter = sin(15.1 * t + dot(rest, vec3(8.7, -9.1, 6.5)) + ripple);

    float bend = .012 + .052 * gust + .034 * sway + .012 * ripple;
    float twist = .016 * ripple + .009 * flutter;
    vec2 xz = field.xy * bend + vec2(-field.y, field.x) * twist;
    float lift = .007 * flutter + .011 * ripple - .12 * bend;
    return vec3(xz.x, lift, xz.y) * flexibility * field.z;
}

vec3 windOffset(vec3 rest, vec4 field)
{
    // Low hedges are stiff. The exposed canopy bends further than the undergrowth.
    float flexibility = smoothstep(.08, .85, rest.y) * (.36 + .64 * smoothstep(1.0, 5.0, rest.y));
    return windDisplacement(rest, field, flexibility);
}

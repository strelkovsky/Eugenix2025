vec3 film(vec3 x)
{
    return clamp(x * (2.51 * x + .03) / (x * (2.43 * x + .59) + .14), 0.0, 1.0);
}

vec3 toneMap(vec3 c, vec2 uv, float exposure)
{
    vec2 d = uv - .5;
    c *= exposure * (1.0 - .72 * dot(d, d));
    vec3 rgb = film(max(c - .009, vec3(0)));
    rgb = mix(vec3(dot(rgb, vec3(.2126, .7152, .0722))), rgb, 1.18);
    return max(rgb, vec3(0));
}

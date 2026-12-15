layout(std140, binding = 0) uniform Frame
{
    mat4 vp;
    mat4 inverseVP;
    mat4 lightVP;
    vec4 eye;
    vec4 sun;
    vec4 settings; // Exposure, bloom, haze, first downsample.
    vec4 material; // Foliage, glass, emissive map, packed material map.
};

vec3 worldPosition(vec2 uv, float depth)
{
    vec4 p = inverseVP * vec4(uv * 2.0 - 1.0, depth, 1);
    return p.xyz / p.w;
}

vec3 sky(vec3 ray)
{
    float cosine = clamp(dot(ray, sun.xyz), 0.0, 1.0);
    float elevation = pow(clamp(ray.y, 0.0, 1.0), 0.26);
    vec3 blue = mix(vec3(1.7, 1.83, 1.91), vec3(.035, .27, .73), elevation);
    return blue + vec3(1, .74, .40) * (1.25 * pow(cosine, 9.0) + 6.0 * pow(cosine, 160.0)
                                        + 40.0 * smoothstep(.99989, .99996, cosine));
}

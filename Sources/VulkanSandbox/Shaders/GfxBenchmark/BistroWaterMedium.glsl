float waterVisibility(vec3 point)
{
    // Use the full-scene tile even when cropped cascades are active.
    vec3 q = (lightVP * vec4(point, 1)).xyz;
    if (q.z <= 0.0 || q.z >= 1.0 || max(abs(q.x), abs(q.y)) >= 1.0)
        return 1.0;
    vec2 st = globalShadowUV(.5 + .5 * q.xy);
    return step(q.z - .00012, textureLod(shadowAtlas, st, 0.0).r);
}

// Advect the fine suspended material with the same current as the visible grains.
float suspension(vec3 point, float seconds)
{
    vec2 flow = point.xz - vec2(.021, -.009) * seconds;
    return cloudField(3.5 * (flow + vec2(.44, -.76) * point.y));
}

const float shaftRange = 1.6;

// Approximate unresolved grains as a continuous, drifting medium.
vec3 mediumExtinction(vec3 midpoint, vec2 matter)
{
    vec3 extinction = waterExtinction();
    if (matter.x > 0.0)
    {
        float silt = suspension(midpoint, matter.y);
        extinction += vec3(.32, .36, .38) * (waterLight.y * matter.x * silt);
    }
    return extinction;
}

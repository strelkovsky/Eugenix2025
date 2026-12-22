#version 460

layout(binding = 5) uniform sampler2D normalMap;
layout(location = 0) out float depth;

// Estimate relative height from the slopes of a tileable tangent-space map.
// Pair opposite samples so a constant tilt cannot introduce a seam.
float slope(vec2 uv, vec2 dir, float lod)
{
    vec2 xy = textureLod(normalMap, uv, lod).rg * 2.0 - 1.0;
    float z = sqrt(max(.16, 1.0 - dot(xy, xy)));
    return dot(xy, dir) / z;
}

void main()
{
    vec2 size = vec2(textureSize(normalMap, 0));
    vec2 uv = gl_FragCoord.xy / 512.0;
    float height = 0.0;
    // Integrate over progressively wider bands. Filter out fine normal noise
    // and attenuate the broadest bands to keep the result local.
    for (int i = 0; i < 5; ++i)
    {
        float lod = float(i + 2);
        float radius = exp2(lod);
        vec2 x = vec2(radius / size.x, 0);
        vec2 y = vec2(0, radius / size.y);
        float u = slope(uv + x, vec2(1, 0), lod) - slope(uv - x, vec2(1, 0), lod);
        float v = slope(uv + y, vec2(0, 1), lod) - slope(uv - y, vec2(0, 1), lod);
        height += (u + v) * radius / (1.0 + radius / 24.0);
    }
    depth = clamp(.45 - height * .028, 0.0, 1.0);
}

// Shared by Terrain.h (GLM) and the glTF material pass. XZ, elevation
// and 1 - abs(normal.y) are all in world space. No page-relative random seeds.
#ifndef BIOME_FN
#define BIOME_FN
#endif

BIOME_FN float biomeCorner(ivec2 cell, uint seed)
{
    uint h = uint(cell.x) * 0x8da6b343u ^ uint(cell.y) * 0xd8163841u ^ seed * 0xcb1ab31fu;
    h ^= h >> 16;
    h *= 0x7feb352du;
    h ^= h >> 15;
    h *= 0x846ca68bu;
    h ^= h >> 16;
    return float(h >> 8) * (1.0f / 16777216.0f) - 0.5f;
}

BIOME_FN float biomeNoise(vec2 p, uint seed)
{
    ivec2 cell = ivec2(floor(p));
    vec2 f = fract(p);
    f = f * f * (3.0f - 2.0f * f);
    return mix(mix(biomeCorner(cell, seed), biomeCorner(cell + ivec2(1, 0), seed), f.x),
               mix(biomeCorner(cell + ivec2(0, 1), seed), biomeCorner(cell + ivec2(1, 1), seed), f.x), f.y);
}

// Blend dry grassland, meadow, woodland and exposed rock. Low basins
// collect moisture while elevation and steep slopes limit the canopy.
BIOME_FN vec4 biomeWeights(vec2 worldXZ, float elevation, float slope, vec4 climate)
{
    uint seed = uint(climate.x);
    vec2 p = worldXZ / climate.z;
    float rain = biomeNoise(p * 0.23f, seed) + 0.46f * biomeNoise(p * 0.57f, seed + 37u)
               + 0.16f * biomeNoise(p * 1.53f, seed + 91u);
    float moisture = climate.y + 0.90f * rain - 0.24f * clamp(elevation, -0.5f, 1.5f) - 0.65f * slope;
    float high = smoothstep(0.65f, 1.95f, elevation);
    float rock = max(high, smoothstep(0.09f, 0.29f, slope));
    float wet = smoothstep(0.15f, 0.42f, moisture);
    float trees = smoothstep(0.44f, 0.69f, moisture) * (1.0f - high);
    return vec4((1.0f - wet) * (1.0f - rock), (wet - trees) * (1.0f - rock),
                trees * (1.0f - rock), rock);
}
#undef BIOME_FN

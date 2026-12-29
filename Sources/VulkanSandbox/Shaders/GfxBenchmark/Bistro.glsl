#if defined(SSR_CAPTURE) || (defined(SSR_REFERENCE) && defined(SSR_STOCHASTIC))
bool ssrTrainingPixel(ivec2 pixel)
{
    uint key = uint(pixel.x) * 1664525u + uint(pixel.y) * 1013904223u;
    return ((key ^ (key >> 16)) & 31u) == 0u;
}
#endif

// The two stages must agree on the task payload even when their local sizes differ.
#ifdef BISTRO_TASK_PAYLOAD
layout(constant_id = 2) const uint taskEntryWords = 2u;
struct Payload { uint entries[taskGroupSize * taskEntryWords]; };
taskPayloadSharedEXT Payload payload;
#endif

struct ReflectionProbe
{
    vec4 center; // XYZ in street space, W is the horizontal blend distance.
    vec4 lower;
    vec4 upper;
};

#ifdef GLTF_MATERIAL
struct PropellerPacket
{
    vec4 source; // XZ, age and load. The splash pass receives the original XZ.
    vec4 jet;    // Exhaust direction XZ, radius and signed turn.
};

struct BoatWake
{
    vec4 bounds; // Minimum and maximum XZ including the spreading wake.
    vec4 hull;   // Current stern XZ and forward direction.
    vec4 shape;  // Half length, half beam, current speed, path size.
    vec4 path[7]; // Stern XZ, age, speed at emission.
};
#endif

layout(std140, binding = 0) uniform Frame
{
    mat4 vp;
    mat4 inverseVP;
    mat4 lightVP;
    vec3 eye;
    float specularAA; // 0: material only, 1: derivatives, 2: filtered normals and variance.
    vec4 sun;
    vec4 settings; // Exposure, bloom, haze, first downsample.
    vec4 material; // Foliage, glass, emissive map, roughness scale (zero without a map).
    vec4 positionStep; // XYZ position decoding, W is legacy (0), analytic PBR (<0) or IBL intensity (>0).
    vec4 probeFrame; // Cosine, sine, mode (0 global, 1 local, 2 corrected), sky (0 classic, 1 day/dusk, 2 night).
    ReflectionProbe probes[2];
    vec4 shadowFilter; // Texels per depth unit, maximum radius, receiver slope scale, far UV width.
    vec4 cascades[2]; // XY centre in far NDC, Z projection scale, W split depth in metres.
    vec4 lamps[12]; // World-space centre and radius.
    vec4 localShadow; // Enabled, near plane, tile size, projection scale.
    mat4 rainVP;
    vec4 weather; // Wetness, rainfall, elapsed seconds, shelter tile size.
    vec4 clouds; // Coverage, XZ wind displacement (m), extinction per metre.
    vec4 wind; // Direction XZ, amplitude, seconds.
    vec4 shafts; // Strength (zero disables shafts), light-space centre XY and map span (m).
#ifdef GLTF_MATERIAL
    vec4 terrainMaterial; // Projection mode, tiles per unit, axis exponent and normal strength.
    vec4 terrainDetail;   // Microdetail strength, tiles per unit, fade end and distance fog density.
    vec4 terrainClimate;  // Stream seed, moisture, region scale, mode (off, shaded, map).
    vec4 terrainWater;    // Level, shore height (zero disables water), wave strength, seconds.
    vec4 waterLight;     // Caustic gain, density, submerged IOR (zero disables), TIR mask or negative port radius in BLEND.
    vec4 waterOptics; // Reflection, refraction, cloud layer enabled, planar projection scale (0 = screen).
    vec4 waterResponse; // Active count, ripple gain, splash gain, wake count.
    vec4 impacts[8];    // World XZ, elapsed seconds, impulse.
    vec4 wakeSettings; // Trail, bow wave and foam gains.
    BoatWake boatWakes[3];
    vec4 lakeFlow; // Accumulated current displacement XZ, world units.
    vec4 washSettings; // Count, wash gain, spray gain, airborne count.
    vec4 washBounds;
    PropellerPacket wash[12];
#ifdef UNDERWATER
    mat4 bottomVP;    // Actual raster camera (including jitter) of the last lake bed capture.
#endif
#endif
};

#ifdef GLTF_MATERIAL
vec3 lakeBeam()
{
    return refract(-sun.xyz, vec3(0, 1, 0), 1.0 / 1.333);
}

vec3 waterExtinction()
{
    return vec3(3.2, 1.42, .85) * waterLight.y;
}
#endif

// The left square is the original full-scene map. The two half-size tiles
// on its right can be refreshed independently of the probe and atmosphere.
vec2 globalShadowUV(vec2 st)
{
    return st * vec2(shadowFilter.w, 1.0);
}

// A fragment in the last 15% of a split samples both maps. The same weights
// drive the debug view. View-space depth is independent of TAA jitter.
vec3 cascadeWeights(vec3 world)
{
    float depth = (vp * vec4(world, 1)).w;
    vec2 ends = vec2(cascades[0].w, cascades[1].w);
    vec2 fade = smoothstep(.85 * ends, ends, vec2(depth));
    return vec3(1.0 - fade.x, fade.x - fade.y, fade.y);
}

bool night()
{
    return probeFrame.w == 2.0;
}

const int cafeCount = 6;
int lampCount()
{
    return night() ? lamps.length() : cafeCount;
}

bool usePBR()
{
    return positionStep.w != 0.0;
}

#ifdef BISTRO_TASK_PAYLOAD
bool meshletSingleSided(uint counts)
{
    return (counts & (1u << 18)) != 0 || (material.y != 0 && (counts & (1u << 19)) != 0);
}
#endif

#ifdef PACKED_VERTICES
// Same 16 bytes for integer vertex fetch and std430. See Packing.h.
vec3 decodePosition(uvec4 v)
{
    uint z = ((v.x >> 21) & 1023u) | ((v.y >> 21) << 10);
    uvec3 q = uvec3(v.xy & 0x1fffffu, z);
    return (vec3(q) - 1048575.0) * positionStep.xyz;
}

vec3 decodeNormal(uvec4 v)
{
    if ((v.x & 0x80000000u) != 0)
        return vec3(0);
    vec2 p = vec2(v.zw & 1023u) * (2.0 / 1023.0) - 1.0;
    vec3 n = vec3(p, 1.0 - abs(p.x) - abs(p.y));
    if (n.z < 0.0)
        n.xy = (1.0 - abs(n.yx)) * mix(vec2(-1), vec2(1), greaterThanEqual(n.xy, vec2(0)));
    return normalize(n);
}

vec2 decodeUV(uvec4 v)
{
    return uintBitsToFloat(v.zw & 0xfffffc00u);
}
#endif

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

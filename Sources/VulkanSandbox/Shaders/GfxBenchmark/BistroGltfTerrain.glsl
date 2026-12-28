// The terrain is opaque. Its albedo alpha carries the planting mask and its
// three linear maps store signed slopes (RG), colour variation and roughness.
layout(binding = 16) uniform sampler2D terrainSplatMap;
layout(binding = 17) uniform sampler2D terrainDetailMap;
layout(location = 9) in vec4 groundFrame; // Local smooth normal and morphed height.

// Share the warped wave fronts between the surface normal and the
// approximate ray footprint on submerged receivers.
const vec2 waveDirection[4] = vec2[](vec2(12, 5), vec2(-9, 17), vec2(41, -21), vec2(30, 52));
const vec2 waveSlope[4] = vec2[](vec2(.023, .012), vec2(-.014, .022), vec2(.024, -.015), vec2(.015, .025));

vec4 lakePhases(vec2 p, float t, uint seed)
{
    float warp = biomeNoise(p * 2.4 + vec2(.25, -.17) * t, seed);
    float ripple = biomeNoise(p * 8.7 + vec2(-.37, .42) * t, seed + 17u);
    return vec4(dot(p, waveDirection[0]) + t * 1.5 + 6.0 * warp,
                dot(p, waveDirection[1]) - t * 1.9 - 5.0 * warp,
                dot(p, waveDirection[2]) + t * 3.1 + 4.0 * ripple,
                dot(p, waveDirection[3]) - t * 3.7 - 5.0 * ripple);
}

float lakeCaustics(float depth, float footprint)
{
    float strength = waterLight.x * (1.0 - smoothstep(.009, .055, footprint));
    if (strength <= 0.0 || terrainWater.z <= 0.0 || night() || sun.y <= 0.0)
        return 1.0;

    vec3 beam = lakeBeam();
    vec2 entry = world.xz - beam.xz * (depth / -beam.y);
    vec4 curvature = cos(lakePhases(entry, terrainWater.w, uint(terrainClimate.x)));
    mat2 gradient = mat2(0.0);
    for (int i = 0; i < 4; ++i)
        gradient += outerProduct(waveSlope[i], waveDirection[i]) * curvature[i];

    // Linearize refraction about the flat plane. Ignore the warp derivative
    // and soften the focal lines to keep the gain finite at folds.
    float spread = .55 * terrainWater.z * (1.0 - exp(-10.0 * depth));
    float area = determinant(mat2(1.0) - spread * gradient);
    float focus = inversesqrt(area * area + .045);
    float fade = smoothstep(0.0, .045, depth) * exp(-1.5 * depth) * smoothstep(.0, .24, sun.y);
    // Match unit area at rest and compensate for the growing bright tail
    // as the waves steepen. Small ripples must approach neutral gain.
    float meanFocus = inversesqrt(1.045) + .30 * smoothstep(0.0, .45, spread);
    return max(.15, 1.0 + strength * fade * (focus - meanFocus));
}

// Signed depth is sampled from the same streamed pages and outer rings as
// the ground. Hardware depth testing clips the actual waterline against LOD.
vec3 lakeSurface(vec3 v, out vec4 colour, out vec2 rm)
{
    float depth = max(0.0, uv.x);
    float t = terrainWater.w;
    vec2 p = world.xz;
    uint seed = uint(terrainClimate.x);
    vec4 wave = sin(lakePhases(p, t, seed));
    float fade = 1.0 - smoothstep(3.0, 18.0, distance(world, eye.xyz));
    float detail = 1.0 - smoothstep(.015, .11, max(length(dFdx(p)), length(dFdy(p))));
    vec2 slope = waveSlope[0] * wave.x + waveSlope[1] * wave.y;
    slope += detail * (waveSlope[2] * wave.z + waveSlope[3] * wave.w);
    vec3 n = normalize(vec3(slope.x * terrainWater.z * fade, 1, slope.y * terrainWater.z * fade));
    float ndv = clamp(dot(n, v), 0.0, 1.0);
    float fresnel = .02 + .98 * pow(1.0 - ndv, 5.0);
    float path = depth / max(ndv, .24);
    float absorption = 1.0 - exp(-4.2 * path);
    vec3 scatter = mix(vec3(.036, .235, .195), vec3(.005, .051, .082), absorption);
    float foam = 1.0 - smoothstep(.008, .065, depth / terrainWater.y);
    foam *= .29 + .54 * biomeNoise(p * 12.0 + slope * terrainWater.z, seed);
    colour.rgb = mix(scatter, vec3(.64, .81, .77), foam);
    // With volume transport the HDR background already includes the water
    // column. Only the interface and the foam contribute extra coverage.
    colour.a = waterLight.y > 0.0 ? mix(.06, .98, fresnel) + foam * .45
                                  : mix(.18, .98, max(absorption, fresnel)) + foam * .1;
    colour.a = min(colour.a, 1.0);
    rm = vec2(.115 + .12 * (1.0 - fade) + .32 * foam, 0);
    return n;
}

void shadeShore(vec3 g, inout vec3 colour, inout float roughness)
{
    float height = (world.y - terrainWater.x) / terrainWater.y;
    float bank = (1.0 - smoothstep(.28, 1.0, height)) * smoothstep(.58, .92, g.y);
    float wet = 1.0 - smoothstep(.02, .44, height);
    vec3 sand = vec3(.37, .268, .136) * clamp(.6 + 4.0 * colour.g, .56, 1.4);
    colour = mix(colour, sand, .82 * bank);
    colour *= mix(vec3(1), vec3(.4, .5, .54), wet);
    roughness = mix(roughness, .29, wet);
}

struct GroundLayer
{
    vec3 slope;
    float tint;
    float roughness;
};

vec2 groundSlope(vec4 sampleValue)
{
    return (sampleValue.rg - 128.0 / 255.0) * 2.0;
}

GroundLayer projectGround(sampler2D layer, vec3 p, vec3 dx, vec3 dy, vec3 axes)
{
    // Each projection contributes a local gradient, never a tangent-space
    // normal with a different "up" axis. Opposite faces share the same chart.
    vec4 top = textureGrad(layer, p.xz, dx.xz, dy.xz);
    vec3 slope = vec3(groundSlope(top), 0).xzy;
    if (terrainMaterial.x == 1.0)
        return GroundLayer(slope, top.b, top.a);

    vec4 side = textureGrad(layer, p.zy, dx.zy, dy.zy);
    vec4 front = textureGrad(layer, p.xy, dx.xy, dy.xy);
    slope = axes.x * vec3(0, groundSlope(side).yx) + axes.y * slope + axes.z * vec3(groundSlope(front), 0);
    vec2 values = axes.x * side.ba + axes.y * top.ba + axes.z * front.ba;
    return GroundLayer(slope, values.x, values.y);
}

vec3 groundSurface(vec3 g, inout vec4 base, out float roughness, out vec3 weights, vec4 biome)
{
    // UV remains continuous across all chunks, including the transition grid.
    vec3 local = vec3(uv.x * 4.0 - 2.0, groundFrame.w, uv.y * 4.0 - 2.0);
    if ((gltf.flags.y & 32u) != 0u)
    {
        local = world; // The surface pattern must not restart at a streamed page boundary.
        base.g = .12;
        base.a = 1.0;
    }
    vec3 up = normalize(groundFrame.xyz);
    vec3 axes = pow(abs(up), vec3(terrainMaterial.z));
    axes /= dot(axes, vec3(1));

    vec3 p = local * terrainMaterial.y;
    float bias = exp2(max(0.0, mipBias));
    vec3 dx = dFdx(p) * bias, dy = dFdy(p) * bias;
    GroundLayer turf = projectGround(properties, p * 1.3, dx * 1.3, dy * 1.3, axes);
    GroundLayer soil = projectGround(emission, p, dx, dy, axes);
    GroundLayer rock = projectGround(occlusion, p * .64, dx * .64, dy * .64, axes);

    float high = smoothstep(.08, .51, local.y);
    float slope = 1.0 - abs(up.y);
    float stone = smoothstep(.075, .295, slope + .085 * high + .12 * (rock.tint - .5));
    float cover = smoothstep(.08, .94, base.a + .42 * (turf.tint - soil.tint));
    float grass = cover * (1.0 - .68 * high) * (1.0 - .38 * smoothstep(.04, .20, slope));
    weights = vec3((1.0 - stone) * grass, (1.0 - stone) * (1.0 - grass), stone);

    if (terrainClimate.w > 0.0)
    {
        float green = dot(biome.xyz, vec3(.32, .94, .58));
        green = clamp(green + .26 * (turf.tint - soil.tint), 0.0, 1.0);
        float exposed = max(biome.w, .45 * stone);
        weights = vec3((1.0 - exposed) * green, (1.0 - exposed) * (1.0 - green), exposed);
    }

    // RGB is normalised and premultiplied by A before mip generation.
    // Renormalise after filtering to account for quantisation at low opacity.
    if ((gltf.flags.y & 16u) != 0u)
    {
        vec4 paint = texture(terrainSplatMap, uv);
        float sum = dot(paint.rgb, vec3(1));
        if (sum > 0.0)
            weights = mix(weights, paint.rgb / sum, paint.a);
    }

    // Palettes are in linear light. Retain the broad colour variation of the
    // baked map without stretching its fine features down steep rock faces.
    vec3 meadow = mix(vec3(.023, .044, .010), vec3(.145, .198, .046), turf.tint);
    vec3 earth = mix(vec3(.062, .034, .016), vec3(.265, .161, .077), soil.tint);
    vec3 cliff = mix(vec3(.027, .026, .024), vec3(.216, .191, .162), rock.tint);
    if (terrainClimate.w > 0.0)
    {
        // Dry grasses turn straw-coloured. The forest floor is darker and cooler.
        meadow *= biome.x * vec3(2.15, 1.12, .73) + biome.y * vec3(.96, 1.1, 1.04)
                + biome.z * vec3(.46, .71, .72) + biome.w;
        earth *= mix(vec3(1.46, 1.25, .92), vec3(.56, .64, .62), biome.z + .45 * biome.y);
    }
    float mottling = clamp(.75 + 2.2 * base.g, .8, 1.28);
    base = vec4((weights.x * meadow + weights.y * earth) * mottling + weights.z * cliff, 1);
    roughness = dot(weights, vec3(turf.roughness, soil.roughness, rock.roughness));

    // Reconstruct the surface gradient in world space from the two screen
    // derivatives. Account for node scale so replicas have the same relief.
    vec3 localSlope = mat3(turf.slope, soil.slope, rock.slope) * weights;
    vec3 x = dFdx(world), y = dFdy(world);
    vec3 a = cross(y, g), b = cross(g, x);
    float area = dot(x, a);
    vec3 du = dFdx(local), dv = dFdy(local);

    // Independent UV frequency, with explicit derivatives outside the distance
    // branch. Keep the weights view and the far field independent of detail.
    float fade = 1.0 - smoothstep(.5 * terrainDetail.z, terrainDetail.z, distance(eye.xyz, world));
    if (terrainDetail.x > 0.0 && fade > 0.0 && terrainMaterial.x != 3.0)
    {
        float frequency = terrainDetail.y;
        GroundLayer detail = projectGround(terrainDetailMap, local * frequency, du * (bias * frequency),
                                           dv * (bias * frequency), axes);
        float amount = terrainDetail.x * fade * dot(weights, vec3(.65, 1.0, .86));
        base.rgb *= 1.0 + amount * .72 * (detail.tint - .5);
        localSlope += amount * detail.slope;
        roughness = clamp(roughness + amount * .24 * (detail.roughness - .5), .1, 1.0);
    }

    float scale = sqrt((dot(x, x) + dot(y, y)) / max(1e-16, dot(du, du) + dot(dv, dv)));
    vec3 gradient = a * dot(localSlope, du) + b * dot(localSlope, dv);
    if (abs(area) < 1e-14)
        return g;
    return normalize(g + gradient * (scale * terrainMaterial.w / area));
}

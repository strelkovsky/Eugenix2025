// The terrain is opaque. Its albedo alpha carries the planting mask and its
// three linear maps store signed slopes (RG), colour variation and roughness.
layout(binding = 16) uniform sampler2D terrainSplatMap;
layout(binding = 17) uniform sampler2D terrainDetailMap;
layout(location = 9) in vec4 groundFrame; // Local smooth normal and morphed height.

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

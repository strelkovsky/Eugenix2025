#version 460
#if defined(BINDLESS) || defined(GLTF_BINDLESS)
#extension GL_EXT_nonuniform_qualifier : require
#endif
#include "Bistro.glsl"
#ifdef GLTF_MATERIAL
#include "BistroGltf.glsl"
#ifndef GLTF_BINDLESS
layout(binding = 10) uniform sampler2D occlusion;
#endif
#endif

#ifdef BINDLESS
layout(location = 3) flat in uint materialIndex;
#ifdef TASK_SHADER
layout(location = 4) flat in uint singleSided;
#endif
#include "BistroMaterials.glsl"
layout(set = 1, binding = 0) uniform sampler2D textures[512];
#define albedo textures[nonuniformEXT(materials[materialIndex].maps.x)]
#define normals textures[nonuniformEXT(materials[materialIndex].maps.y)]
#define properties textures[nonuniformEXT(materials[materialIndex].maps.z)]
#define emission textures[nonuniformEXT(materials[materialIndex].maps.w)]
#elif !defined(GLTF_BINDLESS)
layout(binding = 5) uniform sampler2D albedo;
layout(binding = 6) uniform sampler2D normals;
layout(binding = 7) uniform sampler2D properties;
layout(binding = 8) uniform sampler2D emission;
#endif
// Material passes reuse the light projection fields. Depth and colour must
// sample the same alpha mip, while static probe captures have zero bias.
#define mipBias shafts.y

layout(location = 0) in vec3 world;
layout(location = 1) in vec3 geometric;
layout(location = 2) in vec2 uv;

// Camera attachment order matches SceneRenderer. Optional lighting terms
// follow the base attachments, then velocity is always last.
#ifdef GLTF_SSR
const int lightLocation = 4;
#elif defined(GLTF_GTAO) || defined(GLTF_CONTACT) || defined(GLTF_SSGI)
const int lightLocation = 2;
#else
const int lightLocation = 1;
#endif
#ifdef GLTF_GTAO
layout(location = lightLocation) out vec4 diffuseIndirect;
const int sunLocation = lightLocation + 1;
#else
const int sunLocation = lightLocation;
#endif
#ifdef GLTF_CONTACT
layout(location = sunLocation) out vec4 directSun;
const int giLocation = sunLocation + 1;
#else
const int giLocation = sunLocation;
#endif

#ifdef GLTF_SSGI
layout(location = giLocation) out vec4 bounceReceiver;
const int motionLocation = giLocation + 1;
#else
const int motionLocation = giLocation;
#endif

#ifdef GLTF_MOTION
layout(location = 6) in vec4 previousClip;
layout(location = 7) in vec3 currentXYW;
layout(location = 8) flat in uint movingNode;
layout(location = motionLocation) out vec4 motionVectors;

vec4 surfaceMotion()
{
    // XY maps the current raster sample to the previous (jittered) raster.
    // Z is expected previous depth, zero when invalid. W stores current depth
    // with the moving-node sign used by TAA. A cleared sky has both depths zero.
    float depth = movingNode != 0u ? -currentXYW.z : currentXYW.z;
    if (previousClip.w <= 0.0 || any(greaterThan(abs(previousClip.xyz), vec3(previousClip.w))))
        return vec4(0, 0, 0, depth);
    vec2 delta = .5 * (previousClip.xy / previousClip.w - currentXYW.xy / currentXYW.z);
    return vec4(delta, previousClip.w, depth);
}
#endif
#ifdef DEPTH_ONLY
void main()
{
    if (texture(albedo, uv, mipBias).a < .38)
        discard;
}
#else
#if defined(GBUFFER) || defined(GLTF_GTAO) || defined(GLTF_CONTACT) || defined(GLTF_SSGI)
#include "BistroGBuffer.glsl"
#endif
#if !defined(GBUFFER) || defined(FORWARD_SSR)
#ifdef WATER_OPTICS
vec3 waterReflection(vec3 ray, vec3 environment);
#endif
#include "BistroLighting.glsl"
#ifdef FORWARD_SSR
layout(location = 3) out vec4 radiance;
#else
layout(location = 0) out vec4 radiance;
#endif
#endif

#if defined(GBUFFER) && !defined(FORWARD_SSR)
layout(binding = 11) uniform sampler2D lampAtlas;
#endif
#include "BistroRain.glsl"
#include "BistroWet.glsl"
#include "BistroParallax.glsl"
#include "BistroWindows.glsl"
#ifdef GLTF_MATERIAL
#include "BistroGltfTerrain.glsl"
#ifdef WATER_OPTICS
#include "BistroGltfWater.glsl"
#endif
#endif

vec3 decodeMapped(mat3 frame, vec3 texel, bool bc5)
{
    vec3 m = texel * 2.0 - 1.0;
    if (bc5)
        m.z = sqrt(max(0.0, 1.0 - dot(m.xy, m.xy)));
#ifdef GLTF_MATERIAL
    m.xy *= gltf.surface.z;
#endif
    return normalize(frame * vec3(m.xy, max(.08, m.z)));
}

// Cotangent frame from world-space derivatives, including mirrored UVs.
vec3 mappedNormal(vec3 n, vec3 view, bool bc5, float thickness, out vec2 st, out float variance,
                  out float reliefVisibility)
{
#ifdef GLTF_MATERIAL
    bool hasNormal = (gltf.flags.y & 1u) != 0u && gltf.surface.z != 0.0;
    if (!hasNormal && thickness <= 0.0)
    {
        st = uv;
        variance = 0.0;
        reliefVisibility = 1.0;
        return n;
    }
#endif
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec3 a = cross(dFdy(world), n);
    float area = dot(dFdx(world), a);
    vec3 b = cross(n, dFdx(world));
    vec3 t = a * dx.x + b * dy.x;
    vec3 bit = a * dx.y + b * dy.y;
    st = uv;
    reliefVisibility = 1.0;
    if (thickness > 0.0)
    {
        vec2 size = reliefSize();
        float footprint = max(length(dx * size), length(dy * size));
        st = parallaxUV(view, n, t, bit, area, footprint, thickness, reliefVisibility);
    }
#ifdef GLTF_MATERIAL
    // A depth-only material still displaces colour and surface maps.
    if (!hasNormal)
    {
        variance = 0.0;
        return n;
    }
#endif
    float scale = inversesqrt(max(1e-16, max(dot(t,t), dot(bit,bit))));
    mat3 frame = mat3(t * scale, bit * scale, n);
    // Use the same footprint for all normal modes. A negative colour bias
    // should not turn into unstable specular detail on wet stone.
    float lod;
    if (shafts.z > 1.0)
    {
        // With AF the hardware LOD can follow the short axis. Use the longer
        // texel gradient to prevent subpixel normal detail from flashing.
        vec2 size = vec2(textureSize(normals, 0));
        vec2 x = dx * size, y = dy * size;
        float footprint = max(dot(x, x), dot(y, y));
        lod = .5 * log2(max(footprint, 1e-8));
    }
    else
        lod = textureQueryLod(normals, uv).y;
    lod += max(0.0, mipBias);
    variance = 0.0;
    if (specularAA < 1.5)
        return decodeMapped(frame, textureLod(normals, st, lod).xyz, bc5);

    // Overlap the four footprints to limit shimmer under projection jitter.
    vec2 p = .375 * dx + .125 * dy;
    vec2 q = .375 * dy - .125 * dx;
    lod += log2(.85);
    vec3 mean = vec3(0);
#ifdef GLTF_MATERIAL
    float mipVariance = 0.0;
#endif
    for (int i = 0; i < 4; ++i)
    {
        vec2 offset = i < 2 ? p : q;
        vec2 tap = st + ((i & 1) == 0 ? offset : -offset);
        vec4 texel = textureLod(normals, tap, lod);
#ifdef GLTF_MATERIAL
        // E[|N.xy|²] - |E[N.xy]|² within this footprint. Ignore the first
        // UNORM step to avoid mistaking quantisation for surface detail.
        vec2 xy = texel.xy * 2.0 - 1.0;
        mipVariance += max(0.0, texel.a - dot(xy, xy) - 1.0 / 255.0);
#endif
        mean += decodeMapped(frame, texel.xyz, bc5);
    }
    mean *= .25;
    // E[|N|²] - |E[N]|² for unit vectors. Reconstruct BC5 Z before averaging.
    float length2 = dot(mean, mean);
    variance = max(0.0, 1.0 - length2);
#ifdef GLTF_MATERIAL
    // Within-tap variance complements the variation between the four taps.
    // Approximate normalTexture.scale in slope space and damp quantised mip noise.
    float strength = gltf.surface.z;
    variance += .25 * mipVariance * .35 * strength * strength;
#endif
    return length2 > 1e-8 ? mean * inversesqrt(length2) : n;
}

void main()
{
#ifdef BINDLESS
#ifdef TASK_SHADER
    // Same per-triangle reference for mixed-facing clusters and disabled cone tests.
    if (singleSided != 0 && !gl_FrontFacing)
        discard;
#endif
    vec4 flags = materials[materialIndex].flags;
#elif defined(GLTF_BINDLESS)
    vec4 flags = gltf.lighting;
#else
    vec4 flags = material;
#endif
    vec4 base = texture(albedo, uv, mipBias);
#ifdef GLTF_MATERIAL
    float lakeFootprint = max(length(dFdx(world)), length(dFdy(world)));
    // Keep MASK coverage identical to the unbiased camera depth prepass.
    if (gltf.emissionCutoff.w >= 0.0 && mipBias != 0.0)
        base.a = texture(albedo, uv).a;
#endif
#ifdef BINDLESS
    // Only the mesh paths set settings.w. All vertices of the meshlet carry the same color.
    if (settings.w != 0.0)
    {
        if (base.a < .38)
            discard;
#ifdef GBUFFER
        // Keep valid normals for the shadow passes. Composite reads the debug albedo directly.
        vec3 normal = dot(geometric, geometric) > 0.0 ? normalize(geometric) : vec3(0, 1, 0);
        storeSurface(world, vec2(1, 0), normal, normal, vec3(0), vec2(0), 1.0);
#endif
#if !defined(GBUFFER) || defined(FORWARD_SSR)
        radiance = vec4(world, 1);
#endif
        return;
    }
#endif
    vec3 v = normalize(eye.xyz - world);
    vec3 g = normalize(geometric);
#ifdef GLTF_MATERIAL
    // A front-facing hillside may interpolate a normal past grazing.
    // Flipping it would turn the crest black. The stream is single-sided.
    if ((gltf.flags.y & 32u) == 0u)
#endif
        g *= dot(g, v) < 0.0 ? -1.0 : 1.0;
    bool pavement = flags.y < 0.0;
    flags.y = max(flags.y, 0.0);
    bool bc5 = flags.x >= 2.0;
    if (bc5)
        flags.x -= 2.0;
#ifdef GLTF_MATERIAL
    float thickness = (gltf.flags.y & 2u) != 0u ? shafts.w : 0.0;
#else
    float thickness = max(0.0, -flags.z) * shafts.w;
    flags.z = max(0.0, flags.z);
    if (pavement)
        thickness *= 1.0 - .65 * weather.x * smoothstep(.5, .95, g.y);
#endif

    float normalVariance, reliefVisibility;
    vec2 st;
    vec3 n;
    vec2 packedRM;
#ifdef GLTF_MATERIAL
    vec3 emissive = vec3(0);
    float materialAO = 1.0;
    vec3 groundWeights = vec3(0);
    bool terrain = (gltf.flags.y & 8u) != 0u;
    vec4 biome = vec4(0);
    if (terrainClimate.w > 0.0 && terrain)
        biome = biomeWeights(world.xz, world.y, 1.0 - abs(normalize(groundFrame.xyz).y), terrainClimate);
    if (terrain)
    {
        reliefVisibility = 1.0;
        normalVariance = 0.0;
        packedRM = vec2(1, 0);
        if (terrainMaterial.x == 0.0)
            n = mappedNormal(g, v, bc5, 0.0, st, normalVariance, reliefVisibility);
        else
            n = groundSurface(g, base, packedRM.x, groundWeights, biome);
        if (terrainWater.y > 0.0)
            shadeShore(g, base.rgb, packedRM.x);
        base.a = 1.0;
    }
    else if ((gltf.flags.y & 128u) != 0u)
    {
        reliefVisibility = 1.0;
        normalVariance = 0.0;
        n = lakeSurface(v, base, packedRM);
    }
    else
#endif
    {
        n = mappedNormal(g, v, bc5, thickness, st, normalVariance, reliefVisibility);
        packedRM = texture(properties, uv, max(0.0, mipBias)).gb;
        vec2 dxUV = dFdx(uv), dyUV = dFdy(uv);
        if (any(notEqual(st, uv)))
        {
            // Original gradients keep the mip stable across ray intersections.
            // Preserve the original alpha for exact agreement with the depth pass.
            float bias = exp2(mipBias);
            base.rgb = textureGrad(albedo, st, dxUV * bias, dyUV * bias).rgb;
            float propertyBias = max(1.0, bias);
            packedRM = textureGrad(properties, st, dxUV * propertyBias, dyUV * propertyBias).gb;
        }
#ifdef GLTF_MATERIAL
        if (thickness > 0.0)
        {
            float bias = exp2(mipBias);
            emissive = textureGrad(emission, st, dxUV * bias, dyUV * bias).rgb;
            materialAO = textureGrad(occlusion, st, dxUV, dyUV).r;
        }
        else
        {
            emissive = texture(emission, uv, mipBias).rgb;
            materialAO = texture(occlusion, uv).r;
        }
        emissive *= gltf.emissionCutoff.rgb;
#endif
    }
#ifdef GLTF_MATERIAL
    if (terrainClimate.w > 0.0 && (gltf.flags.y & 64u) != 0u)
    {
        // Leaf colour follows regional moisture, independent of leaf orientation.
        vec4 cover = biomeWeights(world.xz, world.y, 0.0, terrainClimate);
        base.rgb *= mix(vec3(1), vec3(1.62, .92, .54), cover.x);
        base.rgb *= mix(vec3(1), vec3(.78, .95, 1.12), cover.z);
    }
    base.rgb *= gltf.baseColor.rgb;
    packedRM *= gltf.surface.xy;
#endif
    vec2 rm = mix(vec2(.72, 0), packedRM, float(flags.w > 0.0));
    if (usePBR())
    {
        if (flags.w > 0.0)
            rm.x *= flags.w;

        float amplitude = 1.0;
#ifdef GLTF_MATERIAL
        // An emissive decal may share its material with a wettable surface.
        if (weather.x > 0.0 && gltf.flags.z == 0u && !any(greaterThan(emissive, vec3(.001))))
            amplitude = wetSurface(world, g, rm.y < .8, base.rgb, n, rm.x);
#else
        if (weather.x > 0.0 && flags.x == 0.0 && flags.y == 0.0 && flags.z == 0.0)
            amplitude = wetSurface(world, g, pavement, base.rgb, n, rm.x);
#endif

        if (specularAA > .5)
        {
            // Inter-pixel gradients include curvature and rain ripples. Add
            // intra-pixel normal variance in GGX alpha² space before packing.
            vec3 dx = dFdx(n), dy = dFdy(n);
            float screen = .15 * (dot(dx, dx) + dot(dy, dy));
            float detail = .55 * normalVariance * amplitude * amplitude;
            float alpha = rm.x * rm.x;
            rm.x = sqrt(sqrt(min(1.0, alpha * alpha + min(.12, screen + detail))));
        }
    }
#ifdef GLTF_MATERIAL
    // The glTF pass reuses Frame.wind for the linear RGB multiplier and
    // target material (-1 applies to all). Bindless flags.w holds the AO map.
#ifdef GLTF_BINDLESS
    uint emissionIndex = materialIndex;
#else
    uint emissionIndex = gltf.flags.w;
#endif
    if (wind.w < 0.0 || wind.w == float(emissionIndex))
        emissive *= wind.rgb;
    materialAO = mix(1.0, materialAO, gltf.surface.w);
#ifdef PLANAR_CAPTURE
    // Clip after wind, morphing and material derivatives. A triangle crossing
    // the lake must contribute only the half facing the real camera.
    if (waterLight.z > 0.0 ? world.y > terrainWater.x : world.y < terrainWater.x)
        discard;
#endif
    if (rejectGltfSurface(base.a))
        discard;
#else
    float materialAO = 1.0;
    vec3 emissive = texture(emission, uv, mipBias).rgb * flags.z;
    if (flags.y > 1.0)
    {
        flags.y = 1.0;
        if (night())
            emissive = windowEmission(world, v, base.rgb);
    }

    if (base.a < .38)
        discard;
#endif

#ifdef GLTF_MOTION
    motionVectors = surfaceMotion();
#endif
#ifdef GLTF_SSGI
    // Store diffuse reflectance at full resolution, independent of the incident light.
    vec3 receiver = .96 * base.rgb * (1.0 - rm.y) * materialAO;
    bounceReceiver = vec4(sqrt(clamp(receiver, 0.0, 1.0)), 1.0);
#endif
#if defined(GLTF_SSR) || defined(GLTF_GTAO) || defined(GLTF_CONTACT) || defined(GLTF_SSGI)
    storeNormals(n, g);
#elif defined(GBUFFER)
    storeSurface(base.rgb, rm, n, g, emissive, flags.xy, reliefVisibility);
#endif
#if !defined(GBUFFER) || defined(FORWARD_SSR)
    vec3 receiverNormal = g;
#ifdef GLTF_MATERIAL
    // Convert the foliage flag to optical thickness only after decoding the material.
    // Only the opaque gallery leaves store thickness in alpha. Imported MASK/BLEND
    // materials keep the original coverage test and use the uniform thickness.
    if (flags.x > 0.0)
    {
        float profile = (gltf.flags.y & 4u) != 0u ? mix(.45, 2.4, base.a) : 1.0;
        flags.x = settings.y > 0.0 ? positionStep.z * profile : 0.0;
        if (flags.x > 0.0 && dot(g, sun.xyz) < 0.0)
            receiverNormal = -g;
    }
#endif
#ifdef GLTF_MATERIAL
    if (terrainWater.y > 0.0 && world.y < terrainWater.x && (gltf.flags.y & 128u) == 0u)
        reliefVisibility *= lakeCaustics(terrainWater.x - world.y, lakeFootprint);
#endif
    radiance = shadeBistro(world, g, v, visibility(world, receiverNormal) * reliefVisibility,
                           n, base.rgb, rm, emissive, flags.xy, materialAO);
#ifdef WATER_OPTICS
    if ((gltf.flags.y & 128u) != 0u)
        refractWater(v, n, radiance.rgb, base.a);
#endif
#ifdef GLTF_MATERIAL
    // The wet part already looks directly into the water. Composite
    // the air-facing interface only over the dry part of the port.
    if ((gltf.flags.y & 128u) != 0u && waterLight.w < 0.0)
        base.a *= 1.0 - lakePortCoverage(lakePortDistance(-v, -waterLight.w));
#endif
#ifdef GLTF_MATERIAL
    if (settings.w > 0.0 && cascades[0].z > 0.0)
    {
        vec3 weights = cascadeWeights(world);
        vec3 tint = weights.x * vec3(.12, .95, .38) + weights.y * vec3(1.0, .48, .05) +
                    weights.z * vec3(.12, .42, 1.0);
        radiance.rgb = mix(radiance.rgb, tint, .65);
#ifdef GLTF_GTAO
        diffuseIndirect.rgb *= .35;
#endif
#ifdef GLTF_CONTACT
        directSun.rgb *= .35;
#endif
    }
    if (terrain && (terrainMaterial.x == 3.0 || terrainClimate.w == 2.0))
    {
        // Grass, exposed earth and rock. Keep optional lighting passes from
        // colouring the diagnostic weights a second time.
        radiance.rgb = mat3(vec3(.035, .72, .12), vec3(.96, .29, .034), vec3(.08, .30, .98)) * groundWeights;
        if (terrainClimate.w == 2.0)
            radiance.rgb = biome.x * vec3(.95, .41, .05) + biome.y * vec3(.36, .86, .09)
                         + biome.z * vec3(.009, .15, .10) + biome.w * vec3(.47, .53, .68);
#ifdef GLTF_GTAO
        diffuseIndirect.rgb = vec3(0);
#endif
#ifdef GLTF_CONTACT
        directSun.rgb = vec3(0);
#endif
    }
    if (lodMask >= 128)
    {
        const vec3 levels[3] = vec3[](vec3(.04, .68, .25), vec3(.96, .44, .04), vec3(.09, .27, .96));
        vec2 edge = abs(fract(uv * 8.0 + .5) - .5);
        vec2 grid = smoothstep(vec2(0), max(fwidth(uv) * 12.0, vec2(.0001)), edge);
        float level = lodMask >= 256 ? float(lodMask - 256) / 1024.0 : float(lodMask - 128);
        vec3 tint = mix(levels[int(level)], levels[min(int(level) + 1, 2)], fract(level));
        radiance.rgb = mix(radiance.rgb, tint, .72) * mix(.2, 1.0, min(grid.x, grid.y));
    }
    // Extinguish premultiplied surface light and coverage together. The
    // normal HDR sky composite supplies the missing radiance along this ray.
    if (terrainDetail.w > 0.0 && terrainMaterial.x != 3.0 && terrainClimate.w != 2.0 && lodMask < 128 && settings.w == 0.0)
    {
        float path = distance(world, eye.xyz);
#ifdef PLANAR_CAPTURE
        // The final water pass attenuates the eye-to-water segment.
        if (waterLight.z > 0.0)
            path = 0.0; // The submerged return path is attenuated by the interface pass.
        else
            path *= clamp((world.y - terrainWater.x) / max(world.y - eye.y, 1e-5), 0.0, 1.0);
#endif
        float optical = max(path - 2.5, 0.0) * terrainDetail.w;
        // The closest outer edge is 38 units away, even before a window shift.
        float transmittance = exp(-optical * optical) * (1.0 - smoothstep(30.0, 37.5, path));
        radiance *= transmittance;
#ifdef GLTF_GTAO
        diffuseIndirect.rgb *= transmittance;
#endif
#ifdef GLTF_CONTACT
        directSun.rgb *= transmittance;
#endif
#ifdef GLTF_SSR
        baseRoughness.rgb *= sqrt(transmittance);
        emissionMetal.rgb *= transmittance;
#endif
#ifdef GLTF_SSGI
        bounceReceiver.rgb *= sqrt(transmittance);
#endif
    }
    // Keep HDR coverage for compositing the sky in the presentation pass.
    if (gltf.flags.z != 0u)
        radiance *= base.a * gltf.baseColor.a;
#endif
#endif
}
#endif

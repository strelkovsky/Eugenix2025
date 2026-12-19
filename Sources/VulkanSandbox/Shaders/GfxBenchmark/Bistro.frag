#version 460
#ifdef BINDLESS
#extension GL_EXT_nonuniform_qualifier : require
#endif
#include "Bistro.glsl"

#ifdef BINDLESS
layout(location = 3) flat in uint materialIndex;
#ifdef TASK_SHADER
layout(location = 4) flat in uint singleSided;
#endif
struct Material
{
    uvec4 maps;
    vec4 flags;
};
layout(std430, binding = 1) readonly buffer Materials { Material materials[]; };
layout(set = 1, binding = 0) uniform sampler2D textures[512];
#define albedo textures[nonuniformEXT(materials[materialIndex].maps.x)]
#define normals textures[nonuniformEXT(materials[materialIndex].maps.y)]
#define properties textures[nonuniformEXT(materials[materialIndex].maps.z)]
#define emission textures[nonuniformEXT(materials[materialIndex].maps.w)]
#else
layout(binding = 5) uniform sampler2D albedo;
layout(binding = 6) uniform sampler2D normals;
layout(binding = 7) uniform sampler2D properties;
layout(binding = 8) uniform sampler2D emission;
#endif
layout(location = 0) in vec3 world;
layout(location = 1) in vec3 geometric;
layout(location = 2) in vec2 uv;
#ifdef DEPTH_ONLY
void main()
{
    if (texture(albedo, uv).a < .38)
        discard;
}
#else
#ifdef GBUFFER
#include "BistroGBuffer.glsl"
#endif
#if !defined(GBUFFER) || defined(FORWARD_SSR)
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
#include "BistroWindows.glsl"

// Cotangent frame from world-space derivatives, including mirrored UVs.
vec3 mappedNormal(vec3 n, bool bc5)
{
    vec3 a = cross(dFdy(world), n);
    vec3 b = cross(n, dFdx(world));
    vec3 t = a * dFdx(uv).x + b * dFdy(uv).x;
    vec3 bit = a * dFdx(uv).y + b * dFdy(uv).y;
    float scale = inversesqrt(max(1e-16, max(dot(t,t), dot(bit,bit))));
    vec3 m = texture(normals, uv).xyz * 2.0 - 1.0;
    if (bc5)
        m.z = sqrt(max(0.0, 1.0 - dot(m.xy, m.xy)));
    return normalize((t * m.x + bit * m.y) * scale + n * max(.08, m.z));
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
#else
    vec4 flags = material;
#endif
    vec4 base = texture(albedo, uv);
#ifdef BINDLESS
    // Only the mesh paths set settings.w. All vertices of the meshlet carry the same color.
    if (settings.w != 0.0)
    {
        if (base.a < .38)
            discard;
#ifdef GBUFFER
        // Keep valid normals for the shadow passes. Composite reads the debug albedo directly.
        vec3 normal = dot(geometric, geometric) > 0.0 ? normalize(geometric) : vec3(0, 1, 0);
        storeSurface(world, vec2(1, 0), normal, normal, vec3(0), vec2(0));
#endif
#if !defined(GBUFFER) || defined(FORWARD_SSR)
        radiance = vec4(world, 1);
#endif
        return;
    }
#endif
    vec3 v = normalize(eye.xyz - world);
    vec3 g = normalize(geometric);
    g *= dot(g, v) < 0.0 ? -1.0 : 1.0;
    bool pavement = flags.y < 0.0;
    flags.y = max(flags.y, 0.0);
    bool bc5 = flags.x >= 2.0;
    if (bc5)
        flags.x -= 2.0;
    vec3 n = mappedNormal(g, bc5);
    vec2 rm = mix(vec2(.72, 0), texture(properties, uv).gb, float(flags.w > 0.0));
    if (usePBR())
    {
        if (flags.w > 0.0)
            rm.x *= flags.w;

        if (weather.x > 0.0 && flags.x == 0.0 && flags.y == 0.0 && flags.z == 0.0)
            wetSurface(world, g, pavement, base.rgb, n, rm.x);

        // Widen subpixel highlights before the forward/G-buffer split.
        vec3 dx = dFdx(n), dy = dFdy(n);
        float variance = min(.12, .15 * (dot(dx, dx) + dot(dy, dy)));
        float alpha = rm.x * rm.x;
        rm.x = sqrt(sqrt(min(1.0, alpha * alpha + variance)));
    }
    vec3 emissive = texture(emission, uv).rgb * flags.z;
    if (flags.y > 1.0)
    {
        flags.y = 1.0;
        if (night())
            emissive = windowEmission(world, v, base.rgb);
    }

    if (base.a < .38)
        discard;

#ifdef GBUFFER
    storeSurface(base.rgb, rm, n, g, emissive, flags.xy);
#endif
#if !defined(GBUFFER) || defined(FORWARD_SSR)
    radiance = shadeBistro(world, g, v, visibility(world, g), n, base.rgb, rm, emissive, flags.xy);
#endif
}
#endif

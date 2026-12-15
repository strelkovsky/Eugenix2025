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
layout(binding = 9) uniform sampler2D shadowMap;
#ifndef CAPTURE_STREET
layout(binding = 11) uniform samplerCube street;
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
layout(location = 0) out vec4 radiance;

float visibility(vec3 n)
{
    vec3 p = (lightVP * vec4(world + n * .025, 1)).xyz;
    vec2 st = p.xy * .5 + .5;
    float inside = 1.0 - smoothstep(.93, 1.0, max(abs(p.x), abs(p.y)));
    float bias = .00008 + .00019 * (1.0 - max(0.0, dot(n, sun.xyz)));
    vec2 texel = 1.0 / textureSize(shadowMap, 0);
    float lit = 0.0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
            lit += step(p.z - bias, texture(shadowMap, st + vec2(i, j) * texel).r);
    return mix(.55, lit / 9.0, inside);
}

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

// Light centres at the front door and below the two awnings, in exported world units.
vec3 lanterns(vec3 n)
{
    const vec3 lamps[] = vec3[](
        vec3(-2.95, 4.1, -3.58), vec3(-.85, 4.1, 1.25), vec3(-1.76, 4.5, -7.58),
        vec3(-.01, 4.5, -11.65), vec3(2.75, 4.5, 3.45), vec3(7.2, 4.5, 5.21));
    float irradiance = 0.0;
    for (int i = 0; i < lamps.length(); ++i)
    {
        vec3 delta = lamps[i] - world;
        float d2 = dot(delta, delta);
        float falloff = max(0.0, 1.0 - d2 / 16.0);
        irradiance += max(0.0, dot(n, normalize(delta))) * falloff * falloff / (.4 + d2);
    }
    return vec3(4.0, 1.57, .41) * irradiance;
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
    vec3 v = normalize(eye.xyz - world);
    vec3 g = normalize(geometric);
    g *= dot(g, v) < 0.0 ? -1.0 : 1.0;
    bool bc5 = flags.x >= 2.0;
    if (bc5)
        flags.x -= 2.0;
    vec3 n = mappedNormal(g, bc5);
    vec2 rm = mix(vec2(.72, 0), texture(properties, uv).gb, flags.w);
    vec3 emissive = texture(emission, uv).rgb * flags.z;

    if (base.a < .38)
        discard;

    vec3 l = sun.xyz;
    vec3 h = normalize(l + v);
    float nl = max(0.0, dot(n, l));
    float nv = max(.001, dot(n, v));
    float nh = max(.0, dot(n, h));
    float vh = max(.0, dot(v, h));
    float rough = clamp(rm.x, .22, .97);
    vec3 f0 = mix(vec3(.04), base.rgb, rm.y);
    vec3 f = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
    float a2 = rough * rough * rough * rough;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    float k = (rough + 1.0) * (rough + 1.0) * .125;
    vec3 spec = a2 * f / (4.0 * d * d * mix(nv, 1.0, k) * mix(nl, 1.0, k));
    vec3 diffuse = base.rgb * (1.0 - rm.y);
    vec3 light = vec3(2.55, 1.81, 1.02) * visibility(g);
    float back = max(0.0, -dot(n, l)) * flags.x;
    vec3 direct = light * (((1.0 - f) * diffuse + spec) * nl + back * base.rgb * 1.2);
    vec3 ambient = mix(vec3(.32, .195, .118), vec3(.35, .50, .72), n.y * .5 + .5);
    vec3 reflection = sky(reflect(-v, n)) * (f0 + (1.0 - f0) * pow(1.0 - nv, 5.0));
    vec3 indirect = diffuse * (ambient + lanterns(n)) + reflection * mix(.65, .025, rough);
#ifndef CAPTURE_STREET
    // A single, static street probe is most useful on the windows and polished metal.
    vec3 r = reflect(-v, n);
    vec4 environment = texture(street, r);
    vec3 reflected = mix(sky(r), environment.rgb, environment.a);
    float glass = flags.y * (.31 + .45 * pow(1.0 - nv, 3.0));
    indirect += reflected * (vec3(glass) + f0 * (1.0 - rough) * rm.y * .65);
#endif
    radiance = vec4(direct + indirect + 6.0 * emissive * vec3(1, .71, .40), 1.0);
}
#endif

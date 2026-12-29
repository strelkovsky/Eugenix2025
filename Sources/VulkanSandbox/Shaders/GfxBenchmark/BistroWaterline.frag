#version 460
#define GLTF_MATERIAL
#include "Bistro.glsl"
#include "BistroLakeWaves.glsl"

layout(binding = 5) uniform sampler2D opaqueHDR;
layout(binding = 6) uniform sampler2D opaqueDepth;
layout(binding = 7) uniform sampler2D scatteredHDR;
layout(push_constant) uniform Port
{
    mat4 unused;
    vec4 lens; // Radius, water IOR, refraction strength.
} pc;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;

vec3 cameraRay(vec2 st)
{
    vec4 p = inverseVP * vec4(st * 2.0 - 1.0, 0, 1);
    return normalize(p.xyz - eye * p.w);
}

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec3 ray = cameraRay(uv);
    float radius = pc.lens.x;
    float height = (terrainWater.x - eye.y) / radius;
    float line = lakePortDistance(ray, radius);
    float wet = lakePortCoverage(line);
    vec4 volume = texelFetch(scatteredHDR, pixel, 0);

    // From below the dry window must see the original shore and sky,
    // before TIR, extinction and suspended matter. From above preserve
    // the usual water column behind the transparent lake mesh.
    // Wave crests can move the rim across the horizon. Blend the dry
    // background continuously even when the eye hits the mean plane.
    vec4 opaque = texelFetch(opaqueHDR, pixel, 0);
    vec4 dry = mix(opaque, volume, smoothstep(0.0, .13, -height));
    result = mix(dry, volume, wet);
    if (wet <= 0.0)
        return;

    // A flat camera port bends wet rays towards its optical axis. Fade
    // back to the normal underwater camera as the port fills with water.
    float immersion = 1.0 - smoothstep(.40, 1.0, abs(height));
    float amount = immersion * pc.lens.z;
    vec3 axis = normalize(transpose(vp)[3].xyz);
    vec3 bent = refract(ray, -axis, 1.0 / pc.lens.y);
    float rim = 1.0 - smoothstep(0.0, .021, abs(line));
    bent.y -= rim * .15 * (pc.lens.y - 1.0);
    vec4 clip = vp * vec4(mix(ray, bent, amount), 0);
    vec2 st = .5 + .5 * clip.xy / max(clip.w, 1e-5);
    float valid = 1.0 - smoothstep(.47, .5, max(abs(st.x - .5), abs(st.y - .5)));

    // Reject a sample from the air side or across a close foreground
    // silhouette. A miss falls back to this pixel's unwarped volume.
    st = clamp(st, 0.0, 1.0);
    valid *= lakePortCoverage(lakePortDistance(cameraRay(st), radius));
    ivec2 size = textureSize(opaqueDepth, 0);
    ivec2 other = min(ivec2(st * size), size - 1);
    float z = texelFetch(opaqueDepth, pixel, 0).r;
    float z2 = texelFetch(opaqueDepth, other, 0).r;
    float disparity = abs((inverseVP * vec4(0, 0, z - z2, 0)).w);
    valid *= 1.0 - smoothstep(.20, .70, radius * disparity);
    vec4 through = mix(volume, textureLod(scatteredHDR, st, 0.0), valid);
    // Avoid switching on total internal reflection across an entire
    // wave crest at once as the eye crosses the mean plane.
    if (ray.y > 0.0)
        through = mix(opaque, through, smoothstep(0.0, .08, height));
    // A narrow meniscus absorbs light without changing sky coverage.
    through.rgb *= 1.0 - .38 * rim * amount;
    result = mix(dry, through, wet);
}

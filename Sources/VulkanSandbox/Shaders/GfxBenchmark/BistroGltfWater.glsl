// The transparent pass reuses the two opaque terrain bindings. The snapshot
// contains HDR and positive camera depth, the second texture a mirrored sky layer.
float waterDepth(vec2 st)
{
    ivec2 size = textureSize(terrainSplatMap, 0);
    return texelFetch(terrainSplatMap, clamp(ivec2(st * size), ivec2(0), size - 1), 0).a;
}

#define WATER_COLOUR terrainSplatMap
#include "BistroWaterTrace.glsl"

vec4 traceWater(vec3 ray, bool reflected)
{
    float travel;
    return traceLake(world, ray, reflected, travel);
}

vec3 waterReflection(vec3 ray, vec3 environment)
{
    if (ray.y <= 0.0 || waterOptics.x <= 0.0)
        return environment;

    vec3 skyLight = environment;
    if (waterOptics.z > 0.0)
    {
        // Undo the mirror transform to project a perturbed reflection direction.
        vec4 clip = vp * vec4(ray * vec3(1, -1, 1), 0);
        if (clip.w > 0.0)
        {
            vec2 st = waterUV(clip);
            float edge = 1.0 - smoothstep(.46, .5, max(abs(st.x - .5), abs(st.y - .5)));
            vec4 cloud = textureLod(terrainDetailMap, clamp(st, 0.0, 1.0), 0.0);
            skyLight = mix(environment, environment * cloud.a + cloud.rgb * positionStep.w, edge);
        }
    }
    if (waterOptics.w > 0.0)
    {
        // The mirrored camera flips clip X to preserve front faces. Its wider
        // frustum keeps displaced samples valid beyond the main screen edges.
        // The transparent pass stores the stable camera VP in inverseVP.
        // TAA jitter still applies to refraction and the live cloud layer.
        vec4 clip = inverseVP * vec4(ray * vec3(1, -1, 1), 0);
        if (clip.w > 0.0)
        {
            vec2 st = .5 + .5 * vec2(-clip.x, clip.y) * waterOptics.w / clip.w;
            float edge = 1.0 - smoothstep(.47, .5, max(abs(st.x - .5), abs(st.y - .5)));
            // Water has no AO map. Binding 10 holds premultiplied reflected
            // radiance and coverage, including cutout leaves and distance fog.
            vec4 hit = textureLod(occlusion, clamp(st, 0.0, 1.0), 0.0);
            skyLight = mix(skyLight, hit.rgb + skyLight * (1.0 - hit.a), edge);
        }
        return mix(environment, skyLight, waterOptics.x);
    }
    vec4 hit = traceWater(ray, true);
    return mix(environment, mix(skyLight, hit.rgb, hit.a), waterOptics.x);
}

// The normal BLEND path supplies the undistorted bottom for misses. When a
// refracted sample is valid, replace just that fraction of the background.
void refractWater(vec3 v, vec3 n, inout vec3 light, inout float alpha)
{
    if (waterOptics.y <= 0.0 || alpha >= .995)
        return;
    vec3 ray = refract(-v, n, 1.0 / 1.333);
    if (ray.y >= 0.0)
        return;
    vec4 bottom = traceWater(ray, false);
    float weight = (1.0 - alpha) * bottom.a * waterOptics.y;
    light = (light * alpha + bottom.rgb * weight) / (alpha + weight);
    alpha += weight;
}

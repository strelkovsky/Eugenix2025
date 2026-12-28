#ifdef GLTF_IBL
#include "BistroAtmosphere.glsl"
layout(binding = 7) uniform sampler2D cloudLayer;
layout(binding = 11) uniform samplerCube environment;

// Sample a sparse 3D grid on the unit sphere. Cell padding keeps the
// footprint inside one cell, including across cubemap face boundaries.
vec3 starRadiance(vec3 direction, float yaw)
{
    if (direction.y <= 0.0)
        return vec3(0);
    // Undo the lookup rotation so the stars stay fixed as the moon moves.
    float c = cos(yaw), s = sin(yaw);
    direction.xz = mat2(c, s, -s, c) * direction.xz;
    vec3 p = direction * 92.0;
    uvec3 cell = uvec3(ivec3(floor(p)));
    uint h = cell.x * 1597334677u ^ cell.y * 3812015801u ^ cell.z * 2798796415u;
    h = (h ^ (h >> 16)) * 2246822519u;
    h ^= h >> 13;
    if ((h & 7u) != 0u)
        return vec3(0);
    vec3 center = .25 + .5 * vec3((uvec3(h) >> uvec3(3, 10, 17)) & 127u) / 127.0;
    vec3 delta = fract(p) - center;
    float brightness = float(h >> 24) / 255.0;
    float profile = exp2(-dot(delta, delta) * 195.0);
    vec3 tint = mix(vec3(.64, .79, 1), vec3(1, .84, .64), brightness);
    return tint * profile * (.25 + 2.5 * pow(brightness, 4.0)) * smoothstep(.02, .25, direction.y);
}
#endif
layout(push_constant) uniform Display
{
    mat4 model;
    vec4 tint, params;
    ivec4 mode;
} display;

// Match the camera composition before tone mapping, including partial coverage.
// st addresses the off-screen targets, uv addresses the displayed image.
vec3 sceneRadiance(vec4 scene, vec2 st, vec2 uv)
{
#ifdef GLTF_IBL
    vec2 ndc = vec2(uv.x, 1.0 - uv.y) * 2.0 - 1.0;
    vec3 ray = (display.model * vec4(ndc, 1, 1)).xyz;
    // mode.z bits: 0 = visible disc, 1 = night. Night uses the unfiltered
    // physical sky, freeing the studio blur parameter for the lookup yaw.
    bool lunar = (display.mode.z & 2) != 0;
    vec3 sky = textureLod(environment, ray, lunar ? 0.0 : display.params.z).rgb * display.params.y;
    if (lunar && scene.a < 1.0)
        sky += starRadiance(normalize(ray), display.params.z) * display.params.y;
    float transmission = 1.0;
    if (display.mode.w != 0)
    {
        vec4 layer = textureLod(cloudLayer, st, 0);
        transmission = layer.a;
        sky = sky * transmission + layer.rgb * display.params.y;
    }
    if ((display.mode.z & 1) != 0)
    {
        // The inverse view already rotates into the canonical environment.
        vec3 sun = display.tint.xyz;
        float radius = display.tint.w;
        float distanceToSun = length(normalize(ray) - sun);
#if defined(GLTF_METER) || defined(GLTF_BLUR) || defined(GLTF_DROPLETS)
        // Compute and divergent lens samples cannot rely on screen derivatives.
        vec2 pixel = 2.0 / vec2(textureSize(hdr, 0));
        vec3 dx = ray + display.model[0].xyz * pixel.x;
        vec3 dy = ray + display.model[1].xyz * pixel.y;
        vec2 distances = vec2(length(normalize(dx) - sun), length(normalize(dy) - sun));
        float edge = max(.5 * dot(abs(distances - distanceToSun), vec2(1)), 1e-5);
#else
        float edge = max(.5 * fwidth(distanceToSun), 1e-5);
#endif
        float disc = 1.0 - smoothstep(radius - edge, radius + edge, distanceToSun);
        disc *= transmission * smoothstep(.008, .06, transmission);
        sky += lunar ? vec3(4.0, 4.6, 5.0) * disc :
                       attenuatedSun(vec3(8.7, 6.75, 4.65), sun.y) * (6.0 * disc);
    }
#else
    vec3 sky = mix(vec3(.12, .31, .68), vec3(1.7, 1.42, 1.15), smoothstep(.02, .55, uv.y));
#endif
    return scene.rgb + (1.0 - scene.a) * sky;
}

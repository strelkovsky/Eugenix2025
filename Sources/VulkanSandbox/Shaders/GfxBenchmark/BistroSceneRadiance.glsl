#ifdef GLTF_IBL
#include "BistroAtmosphere.glsl"
layout(binding = 7) uniform sampler2D cloudLayer;
layout(binding = 11) uniform samplerCube environment;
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
    vec3 sky = textureLod(environment, ray, display.params.z).rgb * display.params.y;
    float transmission = 1.0;
    if (display.mode.w != 0)
    {
        vec4 layer = textureLod(cloudLayer, st, 0);
        transmission = layer.a;
        sky = sky * transmission + layer.rgb * display.params.y;
    }
    if (display.mode.z != 0)
    {
        // The inverse view already rotates into the canonical environment.
        vec3 sun = display.tint.xyz;
        float radius = display.tint.w;
        float distanceToSun = length(normalize(ray) - sun);
#ifdef GLTF_METER
        // No screen derivatives in compute. Estimate the disc footprint at
        // the display pixel scale, independently of the histogram grid.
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
        sky += attenuatedSun(vec3(8.7, 6.75, 4.65), sun.y) * (6.0 * disc);
    }
#else
    vec3 sky = mix(vec3(.12, .31, .68), vec3(1.7, 1.42, 1.15), smoothstep(.02, .55, uv.y));
#endif
    return scene.rgb + (1.0 - scene.a) * sky;
}

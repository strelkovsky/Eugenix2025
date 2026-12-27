#version 460
#include "BistroToneMap.glsl"

layout(binding = 5) uniform sampler2D hdr;
#ifdef GLTF_IBL
layout(binding = 11) uniform samplerCube environment;
#endif
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(push_constant) uniform Display
{
    mat4 model;
    vec4 tint, params;
    ivec4 mode;
} display;

void main()
{
    vec4 scene = texture(hdr, vec2(uv.x, 1.0 - uv.y));
#ifdef GLTF_IBL
    vec2 ndc = vec2(uv.x, 1.0 - uv.y) * 2.0 - 1.0;
    vec3 ray = (display.model * vec4(ndc, 1, 1)).xyz;
    vec3 sky = textureLod(environment, ray, display.params.z).rgb * display.params.y;
#else
    vec3 sky = mix(vec3(.12, .31, .68), vec3(1.7, 1.42, 1.15), smoothstep(.02, .55, uv.y));
#endif
    vec3 radiance = scene.rgb + (1.0 - scene.a) * sky;
    color = vec4(toneMap(radiance, uv, display.params.x), 1.0);
}

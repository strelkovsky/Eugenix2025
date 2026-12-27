#version 460
#include "Bistro.glsl"
#include "BistroLights.glsl"
#include "BistroCloudLayer.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 layer;

void main()
{
    // Use the stable camera. The cloud buffer is composed after TAA.
    vec3 ray = normalize(worldPosition(uv, .5) - eye);
    vec4 traced = traceClouds(eye * gltfCloudScale, ray);
    float fade = smoothstep(.025, .24, ray.y);
    layer = mix(vec4(0, 0, 0, 1), traced, fade);
}

#version 460
#include "Bistro.glsl"

layout(binding = 5) uniform sampler2D opaqueHDR;
layout(binding = 6) uniform sampler2D opaqueDepth;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 snapshot;

void main()
{
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec4 colour = texelFetch(opaqueHDR, pixel, 0);
    float z = texelFetch(opaqueDepth, pixel, 0).r;
    // Linear camera depth retains precision in FP16. Zero denotes the sky,
    // which is composited later and must never terminate a water ray.
    vec4 point = inverseVP * vec4(uv * 2.0 - 1.0, z, 1.0);
    float depth = z < 1.0 && point.w > 0.0 ? min(1.0 / point.w, 65000.0) : 0.0;
    snapshot = vec4(colour.rgb, depth);
}

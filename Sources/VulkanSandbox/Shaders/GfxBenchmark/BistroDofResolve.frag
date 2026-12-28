#version 460
#include "BistroFocus.glsl"
#include "BistroToneMap.glsl"

#ifdef GLTF_DOF
#include "BistroSceneRadiance.glsl"
// Binding 7 is reserved for the cloud layer.
layout(binding = 9) uniform sampler2D farLayer;
#else
layout(std430, binding = 2) readonly buffer Exposure { vec4 metering; };
layout(binding = 7) uniform sampler2D farLayer;
#endif
layout(binding = 5) uniform sampler2D scene;
layout(binding = 6) uniform sampler2D depths;
layout(binding = 8) uniform sampler2D nearLayer;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

void main()
{
    ivec2 at = ivec2(gl_FragCoord.xy);
    float radius = cocRadius(depths, at);
    if (focusDisplay.z > 0.0)
    {
        vec3 hue = radius < 0.0 ? vec3(1, .2, .02) : vec3(.02, .38, 1);
        color = vec4(hue * clamp((abs(radius) - .75) / 4.0, 0.0, 1.0), 1);
        return;
    }
    vec4 center = texelFetch(scene, at, 0);
#ifdef GLTF_DOF
    vec3 sharp = sceneRadiance(center, uv, vec2(uv.x, 1.0 - uv.y));
#else
    vec3 sharp = center.rgb;
#endif
    // Smooth sparse samples in large highlights. Normalize only over valid background taps.
    vec4 farSum = texture(farLayer, uv);
    if (radius > 4.0)
    {
        vec2 d = vec2(.55) / textureSize(farLayer, 0);
        vec4 tent = textureLod(farLayer, uv + d, 0.0) + textureLod(farLayer, uv - d, 0.0) +
                    textureLod(farLayer, uv + vec2(d.x, -d.y), 0.0) +
                    textureLod(farLayer, uv + vec2(-d.x, d.y), 0.0);
        farSum = mix(farSum, .25 * tent, smoothstep(4.0, 9.0, radius));
    }
    vec3 farColor = farSum.a > .001 ? farSum.rgb / farSum.a : sharp;
    vec4 nearColor = texture(nearLayer, uv);
    vec3 hdr = mix(sharp, farColor, smoothstep(.75, 2.5, radius));
#ifdef GLTF_DOF
    // Do not mix the original sharp silhouette back through fractional near
    // coverage. Prefer the visible background, then the blurred foreground.
    if (radius < -.75 && nearColor.a > .001)
    {
        vec3 behind = farSum.a > .001 ? farColor : nearColor.rgb / nearColor.a;
        hdr = mix(hdr, behind, smoothstep(.75, 2.5, -radius));
    }
#endif
    // Premultiplied foreground spreads over the background. Keep the centre sharp at focus.
    hdr = hdr * (1.0 - nearColor.a) + nearColor.rgb;
#ifdef GLTF_DOF
    // Keep scene-linear values for bloom and the final exposure pass.
    color = vec4(hdr, 1);
#else
    float exposure = focusDisplay.y > 0.0 ? metering.x : focusDisplay.x;
    color = vec4(planes.z > 0.0 ? hdr : toneMap(hdr, uv, exposure), 1);
#endif
}

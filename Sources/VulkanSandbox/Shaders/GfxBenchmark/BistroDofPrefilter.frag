#version 460
#include "BistroFocus.glsl"

layout(binding = 5) uniform sampler2D scene;
layout(binding = 6) uniform sampler2D depths;
#ifdef GLTF_DOF
#include "BistroSceneRadiance.glsl"
#endif
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 filtered;

void main()
{
    ivec2 size = textureSize(scene, 0);
    ivec2 base = ivec2(uv * size - .5);
    vec4 taps[4];
    float nearest = lens.z;
    for (int i = 0; i < 4; ++i)
    {
        ivec2 at = clamp(base + ivec2(i & 1, i >> 1), ivec2(0), size - 1);
        vec4 tap = texelFetch(scene, at, 0);
#ifdef GLTF_DOF
        vec2 st = (vec2(at) + .5) / vec2(size);
        tap.rgb = sceneRadiance(tap, st, vec2(st.x, 1.0 - st.y));
#endif
        taps[i] = vec4(tap.rgb, cocRadius(depths, at));
        nearest = min(nearest, taps[i].a);
    }
    // Preserve thin silhouettes. A bright background sample must not become foreground bokeh.
    vec4 sum = vec4(0);
    for (int i = 0; i < 4; ++i)
    {
        float weight = 1.0 - smoothstep(.5, 2.0, taps[i].a - nearest);
        sum += vec4(taps[i].rgb, 1) * weight;
    }
    filtered = vec4(sum.rgb / sum.a, nearest);
}

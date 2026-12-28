#version 460
#include "BistroFocus.glsl"

layout(binding = 5) uniform sampler2D source;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 farLayer;
layout(location = 1) out vec4 nearLayer;

void main()
{
    vec2 pixel = .5 / textureSize(source, 0);
    vec4 center = textureLod(source, uv, 0.0);
    // Expand the gather around near silhouettes, including on the focused side of an edge.
    float reach = abs(center.a);
    for (int i = 0; i < 8; ++i)
    {
        float angle = float(i) * .785398163;
        vec2 offset = vec2(cos(angle), sin(angle)) * (.55 * lens.z);
        reach = max(reach, -textureLod(source, uv + offset * pixel, 0.0).a);
    }
    farLayer = vec4(0);
    nearLayer = vec4(0);
    if (reach < .75)
        return;

    // Vogel disk with a fixed pattern to avoid temporal sparkle after TAA.
    vec4 background = vec4(0), foreground = vec4(0);
    float coverage = 0.0;
    const int count = 48;
    for (int i = 0; i < count; ++i)
    {
        float angle = float(i) * 2.39996323;
        float radius = reach * sqrt(float(i) / float(count));
        vec2 dir = vec2(cos(angle), sin(angle));
        vec2 p = abs(dir);
        float hex = .8660254 / max(p.x, dot(p, vec2(.5, .8660254)));
        vec2 delta = dir * radius * mix(1.0, hex, planes.w);
        vec4 tap = textureLod(source, uv + delta * pixel, 0.0);

        // A sample contributes only if its own projected aperture reaches this pixel.
        float weight = clamp(.5 + .5 * (abs(tap.a) - radius), 0.0, 1.0);
        float nearWeight = weight * smoothstep(.5, 1.5, -tap.a);
        float farWeight = weight * smoothstep(.5, 1.5, tap.a);
        // Behind a defocused foreground edge we need an estimate of the
        // occluded background, even when that background is in focus.
        if (focusDisplay.w > 0.0 && center.a < -.75)
            farWeight = smoothstep(-.75, .0, tap.a);
        float peak = max(tap.r, max(tap.g, tap.b));
        float boost = 1.0 + lens.w * smoothstep(1.0, 5.0, peak);
        vec4 sampleColor = vec4(tap.rgb, 1) * boost;
        foreground += sampleColor * nearWeight;
        background += sampleColor * farWeight;
        // Highlight weighting changes color only. Coverage is geometric.
        coverage += nearWeight;
    }
    if (background.a > .001)
        farLayer = vec4(background.rgb / background.a, 1);
    float alpha = min(coverage / float(count) * 1.08, 1.0);
    nearLayer = vec4(foreground.rgb / max(foreground.a, .001) * alpha, alpha);
}

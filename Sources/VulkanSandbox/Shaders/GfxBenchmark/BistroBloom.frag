#version 460
#include "Bistro.glsl"

layout(binding = 5) uniform sampler2D source;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

void main()
{
    vec2 pixel = 1.0 / textureSize(source, 0);
    vec3 c = vec3(0);
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i)
        {
            vec3 s = texture(source, uv + vec2(i, j) * pixel * 1.5).rgb;
            float peak = max(s.r, max(s.g, s.b));
            s *= 1.0 - settings.w * min(1.0, .85 / max(peak, .001));
            c += s * float((2 - abs(i)) * (2 - abs(j)));
        }
    color = vec4(c / 16.0, 1);
}

#version 460
#include "common.glsl"
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;
layout(binding = 5) uniform sampler2D source;

void main()
{
    vec3 c = texture(source, uv).rgb;
    if (lesson == LearnFramebuffers)
    {
        if (option == 1)
            c = 1. - c;
        if (option == 2)
            c = vec3(dot(c, vec3(.2126, .7152, .0722)));
        if (option >= 3)
        {
            vec3 sum = vec3(0);
            for (int y = -1; y <= 1; y++)
                for (int x = -1; x <= 1; x++)
                {
                    float w = float((2-abs(x))*(2-abs(y)))/16.;
                    sum += texture(source, uv + vec2(x,y)/300.).rgb * (option == 3 ? 1. : w);
                }
            c = option == 3 ? 10.*c-sum : sum;
        }
    }
    color = vec4(c, 1);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float threshold;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D hdrImage;

layout(location=0) out vec4 color;

vec3 extract(vec3 source)
{
    float luminance = dot(source, vec3(0.2126, 0.7152, 0.0722));
    return source * max(luminance - threshold, 0.0) / max(luminance, 0.00001);
}

void main()
{
    // Sample all four source pixels before averaging so small highlights
    // are not lost when the bloom buffer is reduced to half resolution.
    ivec2 sourceSize = textureSize(hdrImage, 0);
    ivec2 base = ivec2(gl_FragCoord.xy) * 2;
    vec3 sum = vec3(0.0);
    int count = 0;
    for (int y = 0; y < 2; ++y)
    {
        for (int x = 0; x < 2; ++x)
        {
            ivec2 p = base + ivec2(x, y);
            if (all(lessThan(p, sourceSize)))
            {
                sum += extract(max(texelFetch(hdrImage, p, 0).rgb, vec3(0.0)));
                ++count;
            }
        }
    }
    color = vec4(sum / float(max(count, 1)), 1.0);
}

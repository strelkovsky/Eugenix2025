#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec2 direction;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D sourceImage;

layout(location=0) out vec4 color;

void main()
{
    // Normalized Gaussian, sigma approximately 2, radius 4.
    const float weights[5] = float[5](0.2041637, 0.1801738, 0.1238315, 0.0662822, 0.0276306);
    vec2 stepUV = direction / vec2(textureSize(sourceImage, 0));
    vec3 sum = texture(sourceImage, uv).rgb * weights[0];
    for (int i = 1; i < 5; ++i)
    {
        vec2 offset = stepUV * float(i);
        sum += (texture(sourceImage, uv + offset).rgb + texture(sourceImage, uv - offset).rgb) * weights[i];
    }
    color = vec4(sum, 1.0);
}

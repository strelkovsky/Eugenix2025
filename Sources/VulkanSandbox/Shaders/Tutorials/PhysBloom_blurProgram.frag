#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float filterRadius;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D sourceImage;

layout(location=0) out vec4 color;
void main()
{
    vec2 d = vec2(filterRadius) / vec2(textureSize(sourceImage, 0));
    vec3 sum = texture(sourceImage, uv).rgb * 4.0;
    sum += (texture(sourceImage, uv + vec2(d.x, 0)).rgb + texture(sourceImage, uv - vec2(d.x, 0)).rgb) * 2.0;
    sum += (texture(sourceImage, uv + vec2(0, d.y)).rgb + texture(sourceImage, uv - vec2(0, d.y)).rgb) * 2.0;
    sum += texture(sourceImage, uv + vec2(d.x, d.y)).rgb + texture(sourceImage, uv - vec2(d.x, d.y)).rgb;
    sum += texture(sourceImage, uv + vec2(d.x, -d.y)).rgb + texture(sourceImage, uv + vec2(-d.x, d.y)).rgb;
    color = vec4(sum / 16.0, 1.0);
}

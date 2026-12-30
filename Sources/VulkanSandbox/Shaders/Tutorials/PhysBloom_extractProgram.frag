#version 460


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D sourceImage;

layout(location=0) out vec4 color;
void main()
{
    vec2 d = 0.5 / vec2(textureSize(sourceImage, 0));
    vec3 sum = texture(sourceImage, uv + vec2(-d.x, -d.y)).rgb;
    sum += texture(sourceImage, uv + vec2(d.x, -d.y)).rgb;
    sum += texture(sourceImage, uv + vec2(-d.x, d.y)).rgb;
    sum += texture(sourceImage, uv + vec2(d.x, d.y)).rgb;
    color = vec4(sum * 0.25, 1.0);
}

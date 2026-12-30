#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec4 rect;
    layout(offset=16) vec4 tint;
    layout(offset=32) int circle;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D spriteTexture;

layout(location=0) out vec4 color;
void main()
{
    if (circle != 0 && length(uv - 0.5) > 0.5) discard;
    color = tint * texture(spriteTexture, uv);
}

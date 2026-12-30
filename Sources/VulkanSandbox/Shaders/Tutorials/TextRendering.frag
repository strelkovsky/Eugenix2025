#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec2 viewportSize;
    layout(offset=16) vec3 textColor;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D glyph;

layout(location=0) out vec4 color;
void main()
{
    color = vec4(textColor, texture(glyph, uv).r);
}

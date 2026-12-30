#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec2 center;
    layout(offset=16) vec2 halfSize;
};


layout(binding=5) uniform sampler2D image;

layout(location=0) in vec2 uv;

layout(location=0) out vec4 color;

void main()
{
    color = texture(image, uv);
}

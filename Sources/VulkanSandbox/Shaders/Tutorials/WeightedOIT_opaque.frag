#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec4 rect;
    layout(offset=16) float depth;
    layout(offset=32) vec4 tint;
};


layout(location=0) out vec4 color;
void main() { color = tint; }

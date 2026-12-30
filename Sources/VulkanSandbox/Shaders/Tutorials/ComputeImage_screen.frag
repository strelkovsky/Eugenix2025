#version 460


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D imageTexture;

layout(location=0) out vec4 color;
void main() { color = texture(imageTexture, uv); }

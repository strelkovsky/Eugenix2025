#version 460


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D lighting;

layout(location=0) out vec4 color;
void main() { color = vec4(texture(lighting, uv).rgb, 1.0); }

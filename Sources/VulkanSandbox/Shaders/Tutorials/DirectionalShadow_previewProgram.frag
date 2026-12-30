#version 460


layout(location=0) in vec2 uv;
layout(binding=6) uniform sampler2D depthMap;

layout(location=0) out vec4 color;
void main() {
    float d=texture(depthMap,uv).r;
    color=vec4(vec3(d),1.0);
}

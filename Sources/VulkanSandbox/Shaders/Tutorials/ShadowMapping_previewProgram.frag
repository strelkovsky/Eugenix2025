#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float previewMin;
    layout(offset=16) float previewMax;
};


layout(location=0) in vec2 uv;
layout(binding=6) uniform sampler2D depthMap;

layout(location=0) out vec4 color;

void main()
{
    float depth = texture(depthMap, uv).r;
    depth = clamp((depth - previewMin) / max(previewMax - previewMin, 0.001), 0.0, 1.0);
    color = vec4(vec3(depth), 1.0);
}

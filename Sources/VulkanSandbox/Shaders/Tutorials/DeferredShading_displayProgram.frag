#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) int viewMode;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D positions;
layout(binding=6) uniform sampler2D albedo;
layout(binding=7) uniform sampler2D normals;
layout(binding=8) uniform sampler2D texCoords;

layout(location=0) out vec4 color;

vec3 visualize(int channel, vec2 screenUV) {
    vec4 p = texture(positions, screenUV);
    if (p.a < 0.5) return vec3(0.055, 0.07, 0.10);
    if (channel == 1) return clamp(p.xyz / 10.0 + 0.5, 0.0, 1.0);
    if (channel == 2) return texture(albedo, screenUV).rgb;
    if (channel == 3) return texture(normals, screenUV).xyz * 0.5 + 0.5;
    return vec3(texture(texCoords, screenUV).rg, 0.0);
}
void main() {
    int channel = viewMode;
    vec2 sampleUV = uv;
    if (viewMode == 0) {
        bool right = uv.x >= 0.5;
        bool top = uv.y >= 0.5;
        channel = top ? (right ? 2 : 1) : (right ? 4 : 3);
        sampleUV = fract(uv * 2.0);
    }
    color = vec4(visualize(channel, sampleUV), 1.0);
}

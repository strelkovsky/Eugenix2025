#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) int mode;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D opaqueColor;
layout(binding=6) uniform sampler2D accumTexture;
layout(binding=7) uniform sampler2D revealTexture;

layout(location=0) out vec4 color;
void main()
{
    vec3 opaque = texture(opaqueColor, uv).rgb;
    if (mode == 0) { color = vec4(opaque, 1.0); return; }
    vec4 accum = texture(accumTexture, uv);
    float reveal = texture(revealTexture, uv).r;
    vec3 transparent = accum.rgb / max(accum.a, 0.00001);
    vec3 result = transparent * (1.0 - reveal) + opaque * reveal;
    if (mode == 2) result = vec3(reveal);
    if (mode == 3) result = transparent;
    color = vec4(result, 1.0);
}

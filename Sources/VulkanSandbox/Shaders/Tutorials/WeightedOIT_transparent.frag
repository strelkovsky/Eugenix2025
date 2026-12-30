#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec4 rect;
    layout(offset=16) float depth;
    layout(offset=32) vec4 tint;
    layout(offset=48) int weighted;
};


layout(location=0) in vec2 uv;

layout(location = 0) out vec4 accumulation;
layout(location = 1) out float revealage;
void main()
{
    if (length(uv - 0.5) > 0.5) discard;
    if (weighted == 0)
    {
        accumulation = tint;
        revealage = 0.0;
        return;
    }
    float weight = clamp(pow(min(1.0, tint.a * 10.0) + 0.01, 3.0) * 100.0 *
                         pow(1.0 - gl_FragCoord.z * 0.9, 3.0), 0.01, 300.0);
    accumulation = vec4(tint.rgb * tint.a, tint.a) * weight;
    revealage = tint.a;
}

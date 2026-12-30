#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float strength;
    layout(offset=16) float frameScale;
    layout(offset=32) int mode;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D sceneTexture;
layout(binding=6) uniform sampler2D velocityTexture;

layout(location=0) out vec4 color;
void main() {
    vec2 motion = texture(velocityTexture, uv).xy;
    if (mode == 2) { color = vec4(vec3(0.5 + motion.x * 15.0, 0.5 + motion.y * 15.0, 0.5), 1.0); return; }
    if (mode == 1) { color = texture(sceneTexture, uv); return; }
    vec2 stepUV = motion * strength * frameScale;
    float limit = 0.12;
    float magnitude = length(stepUV);
    if (magnitude > limit) stepUV *= limit / magnitude;
    vec3 sum = vec3(0.0);
    float total = 0.0;
    const int samples = 12;
    for (int i=0; i<samples; ++i) {
        float t = float(i) / float(samples - 1);
        float w = 1.0 - 0.75 * t;
        vec2 sampleUV = clamp(uv - stepUV * t, vec2(0.0), vec2(1.0));
        sum += texture(sceneTexture, sampleUV).rgb * w;
        total += w;
    }
    color = vec4(sum / total, 1.0);
}

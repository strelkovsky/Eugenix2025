#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 currentMVP;
    layout(offset=64) mat4 previousMVP;
    layout(offset=128) mat4 bone;
    layout(offset=192) mat4 previousBone;
    layout(offset=256) vec3 tint;
};


layout(location=0) in vec2 texCoord;

layout(location=1) in vec4 currentClip;
layout(location=2) in vec4 previousClip;

layout(location=0) out vec4 sceneColor;
layout(location=1) out vec2 velocity;
void main() {
    float checker = mod(floor(texCoord.x * 16.0) + floor(texCoord.y * 4.0), 2.0);
    sceneColor = vec4(tint * mix(0.35, 1.0, checker), 1.0);
    // UV displacement, not NDC displacement: the scale factor is one half.
    velocity = previousClip.w > 0.0001 && currentClip.w > 0.0001
        ? 0.5 * (currentClip.xy / currentClip.w - previousClip.xy / previousClip.w)
        : vec2(0.0);
}

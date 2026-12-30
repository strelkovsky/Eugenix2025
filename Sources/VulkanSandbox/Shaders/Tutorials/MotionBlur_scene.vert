#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 currentMVP;
    layout(offset=64) mat4 previousMVP;
    layout(offset=128) mat4 bone;
    layout(offset=192) mat4 previousBone;
    layout(offset=256) vec3 tint;
};


layout(location=0) in vec3 position;
layout(location=1) in vec2 uv;
layout(location=2) in float weight;

layout(location=0) out vec2 texCoord;

layout(location=1) out vec4 currentClip;
layout(location=2) out vec4 previousClip;
void projectVertex() {
    vec4 p = vec4(position, 1.0);
    vec4 currentPosition = mix(p, bone * p, weight);
    vec4 previousPosition = mix(p, previousBone * p, weight);
    currentClip = currentMVP * currentPosition;
    previousClip = previousMVP * previousPosition;
    gl_Position = currentClip;
    texCoord = uv;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

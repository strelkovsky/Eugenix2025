#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 view;
    layout(offset=64) mat4 inverseProjection;
    layout(offset=128) int mode;
    layout(offset=144) float intensity;
    layout(offset=160) float screenWidth;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D depthMap;
layout(binding=6) uniform sampler2D normals;
layout(binding=7) uniform sampler2D albedo;
layout(binding=8) uniform sampler2D rawAO;
layout(binding=9) uniform sampler2D blurredAO;

layout(location=0) out vec4 color;
vec3 reconstructPosition(vec2 coord, float depth) {
    vec4 clip=vec4(coord*2.0-1.0,depth*2.0-1.0,1.0);
    vec4 p=inverseProjection*clip;
    return p.xyz/p.w;
}
void main() {
    float depth=texture(depthMap,uv).r;
    if (depth>=1.0) { color=vec4(0.035,0.05,0.075,1); return; }
    vec3 pos=reconstructPosition(uv,depth);
    if (mode==5) { color=vec4(clamp(pos/15.0+0.5,0.0,1.0),1.0); return; }
    if (mode==6) { color=vec4(vec3(clamp(-pos.z/25.0,0.0,1.0)),1.0); return; }
    float ao=texture(blurredAO,uv).r;
    if (mode==2 || mode==3) {
        float value=mode==2 ? texture(rawAO,uv).r : ao;
        color=vec4(vec3(value),1); return;
    }
    vec3 n=normalize(texture(normals,uv).xyz);
    vec3 l=normalize(mat3(view)*normalize(vec3(-0.4,1.0,0.5)));
    float diffuse=max(dot(n,l),0.0);
    bool enabled=mode==0 || (mode==4 && gl_FragCoord.x>=screenWidth*0.5);
    float ambient=0.5*(enabled ? mix(1.0,ao,intensity) : 1.0);
    vec3 result=texture(albedo,uv).rgb*(ambient+0.45*diffuse);
    if (mode==4 && abs(gl_FragCoord.x-screenWidth*0.5)<1.0) result=vec3(1);
    color=vec4(result,1);
}

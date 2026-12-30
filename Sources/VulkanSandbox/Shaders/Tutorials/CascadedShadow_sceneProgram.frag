#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 view;
    layout(offset=128) mat4 projection;
    layout(offset=192) mat4 lightVP[4];
    layout(offset=448) vec3 lightDirection;
    layout(offset=464) vec3 tint;
    layout(offset=480) vec2 splitDistances;
    layout(offset=496) float farDistance;
    layout(offset=512) float bias;
    layout(offset=528) bool pcf;
    layout(offset=544) bool singleMap;
    layout(offset=560) bool showCascades;
};


layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 worldNormal;

layout(location=2) in float viewDepth;

layout(binding=5) uniform sampler2DShadow shadow0;
layout(binding=6) uniform sampler2DShadow shadow1;
layout(binding=7) uniform sampler2DShadow shadow2;
layout(binding=8) uniform sampler2DShadow shadowSingle;

layout(location=0) out vec4 color;
float compareMap(int i,vec3 p) {
    if (i==0) return texture(shadow0,p);
    if (i==1) return texture(shadow1,p);
    if (i==2) return texture(shadow2,p);
    return texture(shadowSingle,p);
}
float visibility(int i,vec3 n) {
    vec4 clip=lightVP[i]*vec4(worldPos,1);
    vec3 p=clip.xyz/clip.w*0.5+0.5;
    if (any(lessThan(p,vec3(0))) || any(greaterThan(p,vec3(1)))) return 1.0;
    p.z-=bias*(1.0+1.5*(1.0-max(dot(n,lightDirection),0.0)));
    if (!pcf) return compareMap(i,p);
    // All four maps have identical dimensions.
    vec2 texel=1.0/vec2(textureSize(shadow0,0));
    float sum=0.0;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x)
        sum+=compareMap(i,vec3(p.xy+vec2(x,y)*texel,p.z));
    return sum/9.0;
}
void main() {
    int cascade=viewDepth<=splitDistances.x ? 0 : (viewDepth<=splitDistances.y ? 1 : 2);
    vec3 n=normalize(worldNormal);
    float lit=viewDepth>farDistance ? 1.0 : visibility(singleMap ? 3 : cascade,n);
    float diffuse=max(dot(n,lightDirection),0.0);
    vec3 base=tint;
    if (showCascades && viewDepth<=farDistance) {
        vec3 bands[3]=vec3[3](vec3(1,0.2,0.2),vec3(0.2,1,0.25),vec3(0.2,0.4,1));
        base=mix(base,bands[cascade],0.5);
    }
    color=vec4(base*(0.2+0.8*diffuse*lit),1);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) mat4 lightViewProjection;
    layout(offset=192) vec3 lightDirection;
    layout(offset=208) vec3 tint;
    layout(offset=224) float bias;
    layout(offset=240) bool pcf;
    layout(offset=256) bool showCoverage;
};


layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 worldNormal;

layout(location=2) in vec4 lightClip;
layout(binding=5) uniform sampler2DShadow shadowMap;

layout(location=0) out vec4 color;
void main() {
    vec3 n=normalize(worldNormal);
    vec3 coords=lightClip.xyz/lightClip.w*0.5+0.5;
    bool inside=all(greaterThanEqual(coords,vec3(0))) && all(lessThanEqual(coords,vec3(1)));
    float lit=1.0;
    if (inside) {
        float slopeBias=bias*(1.0+1.5*(1.0-max(dot(n,lightDirection),0.0)));
        float reference=coords.z-slopeBias;
        if (pcf) {
            vec2 texel=1.0/vec2(textureSize(shadowMap,0));
            lit=0.0;
            for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x)
                lit+=texture(shadowMap,vec3(coords.xy+vec2(x,y)*texel,reference))/9.0;
        } else lit=texture(shadowMap,vec3(coords.xy,reference));
    }
    float diffuse=max(dot(n,lightDirection),0.0);
    vec3 result=tint*(0.18+0.82*diffuse*lit);
    if (showCoverage && !inside) result=mix(result,vec3(0.9,0.12,0.7),0.65);
    color=vec4(result,1.0);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 inverseProjection;
    layout(offset=64) float radius;
};


layout(location=0) in vec2 uv;
layout(binding=7) uniform sampler2D aoTexture;
layout(binding=5) uniform sampler2D depthMap;
layout(binding=6) uniform sampler2D normals;

layout(location=0) out float ao;
vec3 reconstructPosition(vec2 coord, float depth) {
    vec4 clip=vec4(coord*2.0-1.0,depth*2.0-1.0,1.0);
    vec4 p=inverseProjection*clip;
    return p.xyz/p.w;
}
void main() {
    float depth=texture(depthMap,uv).r;
    if (depth>=1.0) { ao=1.0; return; }
    float centerZ=reconstructPosition(uv,depth).z;
    vec3 n=normalize(texture(normals,uv).xyz);
    vec2 texel=1.0/vec2(textureSize(aoTexture,0));
    float sum=0.0, total=0.0;
    for (int y=-2;y<=2;++y) for (int x=-2;x<=2;++x) {
        vec2 coord=uv+vec2(x,y)*texel;
        if (any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) continue;
        float neighborDepth=texture(depthMap,coord).r;
        if (neighborDepth>=1.0) continue;
        float neighborZ=reconstructPosition(coord,neighborDepth).z;
        vec3 nn=normalize(texture(normals,coord).xyz);
        float weight=exp(-0.25*float(x*x+y*y))*exp(-abs(centerZ-neighborZ)*8.0/max(radius,0.001))*pow(max(dot(n,nn),0.0),8.0);
        sum+=texture(aoTexture,coord).r*weight; total+=weight;
    }
    ao=total>0.0 ? sum/total : 1.0;
}

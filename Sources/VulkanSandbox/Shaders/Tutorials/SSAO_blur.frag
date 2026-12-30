#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float radius;
};


layout(location=0) in vec2 uv;
layout(binding=7) uniform sampler2D aoTexture;
layout(binding=5) uniform sampler2D positions;
layout(binding=6) uniform sampler2D normals;

layout(location=0) out float ao;
void main() {
    vec4 center=texture(positions,uv);
    if (center.a<0.5) { ao=1.0; return; }
    vec3 n=normalize(texture(normals,uv).xyz);
    vec2 texel=1.0/vec2(textureSize(aoTexture,0));
    float sum=0.0, total=0.0;
    for (int y=-2;y<=2;++y) for (int x=-2;x<=2;++x) {
        vec2 coord=uv+vec2(x,y)*texel;
        if (any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) continue;
        vec4 p=texture(positions,coord);
        if (p.a<0.5) continue;
        vec3 nn=normalize(texture(normals,coord).xyz);
        float weight=exp(-0.25*float(x*x+y*y))*exp(-abs(center.z-p.z)*8.0/max(radius,0.001))*pow(max(dot(n,nn),0.0),8.0);
        sum+=texture(aoTexture,coord).r*weight; total+=weight;
    }
    ao=total>0.0 ? sum/total : 1.0;
}

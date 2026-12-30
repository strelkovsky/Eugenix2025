#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 projection;
    layout(offset=64) mat4 inverseProjection;
    layout(offset=128) vec3 kernel[32];
    layout(offset=640) float radius;
    layout(offset=656) float bias;
};


layout(location=0) in vec2 uv;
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
    if (depth >= 1.0) { ao=1.0; return; }
    vec3 pos=reconstructPosition(uv,depth);
    vec3 n=normalize(texture(normals,uv).xyz);
    // Stable per-pixel rotation spreads the finite kernel's banding into noise.
    float angle=6.2831853*fract(sin(dot(gl_FragCoord.xy,vec2(12.9898,78.233)))*43758.5453);
    vec3 refAxis=abs(n.z)<0.999 ? vec3(0,0,1) : vec3(0,1,0);
    vec3 tangent=normalize(cross(refAxis,n));
    vec3 bitangent=cross(n,tangent);
    vec3 rotatedTangent=tangent*cos(angle)+bitangent*sin(angle);
    mat3 tbn=mat3(rotatedTangent,cross(n,rotatedTangent),n);
    float blocked=0.0;
    for (int i=0;i<32;++i) {
        vec3 samplePosition=pos+tbn*kernel[i]*radius;
        vec4 projected=projection*vec4(samplePosition,1.0);
        if (projected.w<=0.0) continue;
        vec2 sampleUV=projected.xy/projected.w*0.5+0.5;
        if (any(lessThan(sampleUV,vec2(0))) || any(greaterThan(sampleUV,vec2(1)))) continue;
        float neighborDepth=texture(depthMap,sampleUV).r;
        if (neighborDepth>=1.0) continue;
        float neighborZ=reconstructPosition(sampleUV,neighborDepth).z;
        float range=smoothstep(0.0,1.0,radius/max(abs(pos.z-neighborZ),0.0001));
        blocked += (neighborZ >= samplePosition.z + bias ? 1.0 : 0.0)*range;
    }
    ao=clamp(1.0-blocked/32.0,0.0,1.0);
}

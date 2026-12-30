#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 projection;
    layout(offset=64) vec3 kernel[32];
    layout(offset=576) float radius;
    layout(offset=592) float bias;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D positions;
layout(binding=6) uniform sampler2D normals;

layout(location=0) out float ao;
void main() {
    vec4 pos=texture(positions,uv);
    if (pos.a < 0.5) { ao=1.0; return; }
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
        vec3 samplePosition=pos.xyz+tbn*kernel[i]*radius;
        vec4 projected=projection*vec4(samplePosition,1.0);
        if (projected.w<=0.0) continue;
        vec2 sampleUV=projected.xy/projected.w*0.5+0.5;
        if (any(lessThan(sampleUV,vec2(0))) || any(greaterThan(sampleUV,vec2(1)))) continue;
        vec4 neighbor=texture(positions,sampleUV);
        if (neighbor.a<0.5) continue;
        float range=smoothstep(0.0,1.0,radius/max(abs(pos.z-neighbor.z),0.0001));
        blocked += (neighbor.z >= samplePosition.z + bias ? 1.0 : 0.0)*range;
    }
    ao=clamp(1.0-blocked/32.0,0.0,1.0);
}

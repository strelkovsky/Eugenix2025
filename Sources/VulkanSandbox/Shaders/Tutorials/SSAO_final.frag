#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 view;
    layout(offset=64) int mode;
    layout(offset=80) float intensity;
    layout(offset=96) float screenWidth;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D positions;
layout(binding=6) uniform sampler2D normals;
layout(binding=7) uniform sampler2D albedo;
layout(binding=8) uniform sampler2D rawAO;
layout(binding=9) uniform sampler2D blurredAO;

layout(location=0) out vec4 color;
void main() {
    vec4 p=texture(positions,uv);
    if (p.a<0.5) { color=vec4(0.035,0.05,0.075,1); return; }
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

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) int face;
    layout(offset=16) float lightFar;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform samplerCube shadowMap;

layout(location=0) out vec4 color;
void main() {
    vec2 p=uv*2.0-1.0;
    vec3 dir;
    if (face==0) dir=vec3(1,-p.y,-p.x);
    else if (face==1) dir=vec3(-1,-p.y,p.x);
    else if (face==2) dir=vec3(p.x,1,p.y);
    else if (face==3) dir=vec3(p.x,-1,-p.y);
    else if (face==4) dir=vec3(p.x,-p.y,1);
    else dir=vec3(-p.x,-p.y,-1);
    float d=texture(shadowMap,dir).r;
    float gray=clamp(d / lightFar,0.0,1.0);
    color=vec4(vec3(gray),1.0);
}

#version 460
#include "surface.glsl"

struct Light
{
    vec4 positionType, directionCutoff, ambientOuter, diffuseConstant, specularLinear, quadratic;
};
layout(std430, binding=2) readonly buffer Lighting { Light lights[]; };
layout(binding=5) uniform sampler2D diffuseMap;
layout(binding=6) uniform sampler2D specularMap;

void main()
{
    vec3 n=normalize(normal), v=normalize(frame.eye.xyz-pos);
    vec2 tc=uv;
    vec4 albedo=texture(diffuseMap,tc);
    vec3 specular=obj.mode.x==1?vec3(0):texture(specularMap,tc).rgb;
    vec3 sum=vec3(0);
    for(int i=0;i<lights.length();++i)
    {
        Light lamp=lights[i];
        int type=int(lamp.positionType.w);
        vec3 delta=lamp.positionType.xyz-pos;
        float d=length(delta);
        vec3 l=type==0?-lamp.directionCutoff.xyz:delta;
        l*=inversesqrt(max(dot(l,l),1e-8));
        float a=type==0?1.:1./max(.001,lamp.diffuseConstant.w+lamp.specularLinear.w*d+lamp.quadratic.x*d*d);
        float cone=1.;
        if(type==2)
            cone=clamp((dot(l,-lamp.directionCutoff.xyz)-lamp.ambientOuter.w)/max(.001,lamp.directionCutoff.w-lamp.ambientOuter.w),0.,1.);
        float shine=pow(max(dot(v,reflect(-l,n)),0.),32.);
        sum += lamp.ambientOuter.xyz * albedo.rgb;
        sum += a * cone * (lamp.diffuseConstant.xyz * albedo.rgb * max(dot(l,n),0.)
                           + lamp.specularLinear.xyz * specular * shine);
    }
    color=vec4(sum,albedo.a);
}

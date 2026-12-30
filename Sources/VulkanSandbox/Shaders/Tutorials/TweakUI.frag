#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 objectColor;
    layout(offset=144) vec3 lightColor;
    layout(offset=160) vec3 lightPosition;
    layout(offset=176) vec3 cameraPosition;
    layout(offset=192) float ambient;
    layout(offset=208) float diffuseIntensity;
    layout(offset=224) float attenuation;
};


layout(location=0) in vec3 worldPosition;
layout(location=1) in vec3 worldNormal;

layout(location=0) out vec4 color;
void main() {
    vec3 n=normalize(worldNormal);
    vec3 offset=lightPosition-worldPosition;
    float distanceToLight=length(offset);
    vec3 l=offset/max(distanceToLight,0.0001);
    vec3 v=normalize(cameraPosition-worldPosition);
    float diffuse=max(dot(n,l),0.0);
    float specular=diffuse>0.0 ? 0.25*pow(max(dot(reflect(-l,n),v),0.0),32.0) : 0.0;
    float falloff=1.0/(1.0+attenuation*distanceToLight*distanceToLight);
    vec3 lit=objectColor*ambient+(objectColor*diffuse+vec3(specular))*lightColor*diffuseIntensity*falloff;
    color=vec4(lit,1.0);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 lightPosition;
    layout(offset=144) vec3 tint;
    layout(offset=160) float bias;
    layout(offset=176) float lightFar;
    layout(offset=192) bool shadows;
    layout(offset=208) bool marker;
};


layout(location=0) in vec3 worldPosition;
layout(location=1) in vec3 worldNormal;
layout(binding=5) uniform samplerCube shadowMap;

layout(location=0) out vec4 color;
void main() {
    if (marker) { color = vec4(1.0,0.8,0.23,1.0); return; }
    vec3 fromLight = worldPosition - lightPosition;
    float distanceToLight = length(fromLight);
    vec3 toLight = -fromLight / max(distanceToLight,0.0001);
    vec3 n = normalize(worldNormal);
    float diffuse = max(dot(n,toLight),0.0);
    float visibility = 1.0;
    if (shadows && distanceToLight < lightFar) {
        float storedDistance = texture(shadowMap,fromLight).r;
        float slopeBias = bias * (1.0 + 1.5 * (1.0 - diffuse));
        visibility = distanceToLight - slopeBias <= storedDistance ? 1.0 : 0.0;
    }
    float attenuation = 1.0 / (1.0 + 0.10 * distanceToLight + 0.055 * distanceToLight * distanceToLight);
    color = vec4(tint * (0.12 + visibility * diffuse * attenuation * 2.2),1.0);
}

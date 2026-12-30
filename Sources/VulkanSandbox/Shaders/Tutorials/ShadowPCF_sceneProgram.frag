#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) mat4 lightViewProjection;
    layout(offset=192) vec3 lightDirection;
    layout(offset=208) vec3 tint;
    layout(offset=224) float bias;
    layout(offset=240) float radius;
    layout(offset=256) int mode;
    layout(offset=272) float screenWidth;
};


layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 worldNormal;

layout(location=2) in vec4 lightClip;
layout(binding=5) uniform sampler2DShadow shadowMap;

layout(location=0) out vec4 color;
float visibility(vec3 n, bool pcf) {
    vec3 coords = lightClip.xyz / lightClip.w * 0.5 + 0.5;
    if (coords.z <= 0.0 || coords.z >= 1.0 || any(lessThan(coords.xy,vec2(0.0))) || any(greaterThan(coords.xy,vec2(1.0)))) return 1.0;
    float slopeBias = bias * (1.0 + 1.5 * (1.0 - max(dot(n, lightDirection), 0.0)));
    float reference = coords.z - slopeBias;
    if (!pcf) return texture(shadowMap,vec3(coords.xy,reference));
    vec2 texel = 1.0 / vec2(textureSize(shadowMap,0));
    float sum = 0.0;
    for (int y=-1; y<=1; ++y) for (int x=-1; x<=1; ++x)
        sum += texture(shadowMap,vec3(coords.xy + vec2(x,y)*texel*radius,reference));
    return sum / 9.0;
}
void main() {
    vec3 n = normalize(worldNormal);
    bool pcf = mode == 2 || (mode == 0 && gl_FragCoord.x >= screenWidth * 0.5);
    float lit = visibility(n,pcf);
    float diffuse = max(dot(n, lightDirection),0.0);
    vec3 result = tint * (0.18 + 0.82 * diffuse * lit);
    if (mode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(result,1.0);
}

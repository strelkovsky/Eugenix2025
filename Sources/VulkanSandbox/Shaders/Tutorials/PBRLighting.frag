#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 cameraPosition;
    layout(offset=144) vec3 albedo;
    layout(offset=160) vec3 lightPosition;
    layout(offset=176) float lightIntensity;
    layout(offset=192) float metallic;
    layout(offset=208) float roughness;
    layout(offset=224) float exposure;
    layout(offset=240) int displayMode;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=0) out vec4 color;
const float PI = 3.14159265359;

vec3 fresnelSchlick(float angle, vec3 f0)
{
    return f0 + (1.0 - f0) * pow(1.0 - angle, 5.0);
}

float distributionGGX(float ndh, float r)
{
    float a = r * r;
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 0.000001);
}

float geometrySchlickGGX(float nd, float r)
{
    float k = (r + 1.0) * (r + 1.0) / 8.0;
    return nd / max(nd * (1.0 - k) + k, 0.00001);
}

void main()
{
    vec3 n = normalize(worldNormal);
    vec3 v = normalize(cameraPosition - worldPosition);
    vec3 toLight = lightPosition - worldPosition;
    float distanceSquared = max(dot(toLight, toLight), 0.01);
    vec3 l = toLight * inversesqrt(distanceSquared);
    vec3 h = normalize(v + l);
    float ndv = max(dot(n, v), 0.0);
    float ndl = max(dot(n, l), 0.0);
    float ndh = max(dot(n, h), 0.0);
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 f = fresnelSchlick(max(dot(h, v), 0.0), f0);
    float d = distributionGGX(ndh, roughness);
    float g = geometrySchlickGGX(ndv, roughness) * geometrySchlickGGX(ndl, roughness);
    vec3 specular = d * g * f / max(4.0 * ndv * ndl, 0.0001);
    vec3 diffuse = (1.0 - f) * (1.0 - metallic) * albedo / PI;
    vec3 direct = (diffuse + specular) * lightIntensity * ndl / distanceSquared;
    vec3 result = direct + 0.025 * albedo;
    if (displayMode == 1) result = diffuse * lightIntensity * ndl / distanceSquared;
    if (displayMode == 2) result = specular * lightIntensity * ndl / distanceSquared;
    if (displayMode == 3) result = vec3(metallic, roughness, 0.0);
    if (displayMode != 3) result = vec3(1.0) - exp(-result * exposure);
    color = vec4(result, 1.0);
}

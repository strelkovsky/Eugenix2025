#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) float environmentIntensity;
    layout(offset=144) int iblMode;
    layout(offset=160) vec3 cameraPosition;
    layout(offset=176) vec3 albedo;
    layout(offset=192) vec3 lightPosition;
    layout(offset=208) float lightIntensity;
    layout(offset=224) float metallic;
    layout(offset=240) float roughness;
    layout(offset=256) float exposure;
    layout(offset=272) int displayMode;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;
layout(binding=5) uniform samplerCube irradianceMap;
layout(binding=6) uniform samplerCube prefilteredMap;
layout(binding=7) uniform sampler2D brdfLUT;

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
    vec3 fIbl = f0 + (max(vec3(1.0 - roughness), f0) - f0) * pow(1.0 - ndv, 5.0);
    vec3 irradianceOverPi = texture(irradianceMap, n).rgb;
    vec3 ambientDiffuse = (1.0 - fIbl) * (1.0 - metallic) * irradianceOverPi * albedo;
    vec3 reflection = reflect(-v, n);
    vec3 prefiltered = textureLod(prefilteredMap, reflection, roughness * 4.0).rgb;
    vec2 brdf = texture(brdfLUT, vec2(ndv, roughness)).rg;
    vec3 ambientSpecular = prefiltered * (fIbl * brdf.x + brdf.y);
    vec3 ambient = iblMode == 0 ? vec3(0.0) : ambientDiffuse;
    if (iblMode == 2) ambient += ambientSpecular;
    vec3 result = direct + ambient * environmentIntensity;
    if (displayMode == 1) result = diffuse * lightIntensity * ndl / distanceSquared;
    if (displayMode == 2) result = specular * lightIntensity * ndl / distanceSquared;
    if (displayMode == 3) result = ambientDiffuse * environmentIntensity;
    if (displayMode == 4) result = ambientSpecular * environmentIntensity;
    if (displayMode == 5) result = vec3(metallic, roughness, 0.0);
    if (displayMode != 5) result = vec3(1.0) - exp(-result * exposure);
    color = vec4(result, 1.0);
}

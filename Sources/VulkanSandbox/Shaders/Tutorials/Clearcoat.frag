#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 model;
    layout(offset=128) float clearcoatFactor;
    layout(offset=144) float clearcoatRoughness;
    layout(offset=160) int useClearcoatNormal;
    layout(offset=176) int splitView;
    layout(offset=192) float screenWidth;
    layout(offset=208) vec4 baseColorFactor;
    layout(offset=224) float metallicFactor;
    layout(offset=240) float roughnessFactor;
    layout(offset=256) vec3 cameraPosition;
    layout(offset=272) float lightIntensity;
    layout(offset=288) float environmentIntensity;
    layout(offset=304) float exposure;
    layout(offset=320) int displayMode;
    layout(offset=336) int useNormalMap;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=2) in vec2 uv;
layout(binding=5) uniform sampler2D baseColorMap;
layout(binding=6) uniform sampler2D metallicRoughnessMap;
layout(binding=7) uniform sampler2D normalMap;
layout(binding=8) uniform sampler2D occlusionMap;
layout(binding=9) uniform sampler2D clearcoatNormalMap;

layout(location=0) out vec4 color;
const float PI = 3.14159265359;

vec3 environment(vec3 d)
{
    vec3 sky = mix(vec3(0.06, 0.07, 0.09), vec3(0.35, 0.48, 0.75), smoothstep(-0.15, 0.8, d.y));
    float window = pow(max(dot(d, normalize(vec3(-0.8, 0.6, 0.7))), 0.0), 180.0);
    return sky + vec3(4.0, 3.6, 3.0) * window;
}

float radicalInverse(uint bits)
{
    return float(bitfieldReverse(bits)) * 2.3283064365386963e-10;
}

mat3 basis(vec3 n)
{
    vec3 up = abs(n.z) < 0.999 ? vec3(0, 0, 1) : vec3(1, 0, 0);
    vec3 t = normalize(cross(up, n));
    return mat3(t, cross(n, t), n);
}

vec3 fresnel(float cosTheta, vec3 f0)
{
    return f0 + (1.0 - f0) * pow(1.0 - cosTheta, 5.0);
}

float distribution(float ndh, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 0.000001);
}

float geometryPart(float nd, float roughness)
{
    float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
    return nd / max(nd * (1.0 - k) + k, 0.00001);
}

vec3 linearToSRGB(vec3 value)
{
    return mix(1.055 * pow(max(value, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055,
               value * 12.92, lessThanEqual(value, vec3(0.0031308)));
}

void main()
{
    vec3 albedo = texture(baseColorMap, uv).rgb * baseColorFactor.rgb;
    vec3 mr = texture(metallicRoughnessMap, uv).rgb;
    float metallic = clamp(mr.b * metallicFactor, 0.0, 1.0);
    float roughness = clamp(mr.g * roughnessFactor, 0.045, 1.0);
    float ao = texture(occlusionMap, uv).r;
    vec3 geometricNormal = normalize(worldNormal);
    vec3 dp1 = dFdx(worldPosition);
    vec3 dp2 = dFdy(worldPosition);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);
    vec3 t = dp1 * duv2.y - dp2 * duv1.y;
    vec3 b = -dp1 * duv2.x + dp2 * duv1.x;
    float scale = inversesqrt(max(max(dot(t, t), dot(b, b)), 0.0000001));
    mat3 tangentFrame = mat3(t * scale, b * scale, geometricNormal);
    vec3 n = geometricNormal;
    if (useNormalMap != 0)
    {
        n = normalize(tangentFrame * (texture(normalMap, uv).xyz * 2.0 - 1.0));
    }
    vec3 coatNormal = geometricNormal;
    if (useClearcoatNormal != 0)
    {
        coatNormal = normalize(tangentFrame * (texture(clearcoatNormalMap, uv).xyz * 2.0 - 1.0));
    }
    vec3 v = normalize(cameraPosition - worldPosition);
    float ndv = max(dot(n, v), 0.0001);
    vec3 f0 = mix(vec3(0.04), albedo, metallic);
    vec3 l = normalize(vec3(0.6, 0.8, 1.0));
    vec3 h = normalize(v + l);
    float ndl = max(dot(n, l), 0.0);
    vec3 f = fresnel(max(dot(v, h), 0.0), f0);
    float d = distribution(max(dot(n, h), 0.0), roughness);
    float g = geometryPart(ndv, roughness) * geometryPart(ndl, roughness);
    vec3 direct = ((1.0 - f) * (1.0 - metallic) * albedo / PI + d * g * f / max(4.0 * ndv * ndl, 0.0001)) * ndl * lightIntensity;

    // Integrate an analytic environment: cosine sampling for diffuse and GGX
    // importance sampling for specular. No prefiltered maps or BRDF LUT needed.
    mat3 frame = basis(n);
    vec3 diffuseIBL = vec3(0.0);
    vec3 specularIBL = vec3(0.0);
    const uint samples = 32u;
    float a = roughness * roughness;
    for (uint i = 0u; i < samples; ++i)
    {
        vec2 xi = vec2((float(i) + 0.5) / float(samples), radicalInverse(i));
        float phi = 2.0 * PI * xi.y;
        vec3 cosineDir = vec3(sqrt(xi.x) * cos(phi), sqrt(xi.x) * sin(phi), sqrt(1.0 - xi.x));
        diffuseIBL += environment(frame * cosineDir);
        float cosTheta = sqrt((1.0 - xi.x) / (1.0 + (a * a - 1.0) * xi.x));
        float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
        vec3 halfVector = normalize(frame * vec3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta));
        vec3 sampleLight = reflect(-v, halfVector);
        float sampleNdl = max(dot(n, sampleLight), 0.0);
        float ndh = max(dot(n, halfVector), 0.0001);
        float vdh = max(dot(v, halfVector), 0.0);
        if (sampleNdl > 0.0 && vdh > 0.0)
        {
            float visibility = geometryPart(ndv, roughness) * geometryPart(sampleNdl, roughness) * vdh / max(ndh * ndv, 0.0001);
            specularIBL += environment(sampleLight) * fresnel(vdh, f0) * visibility;
        }
    }
    vec3 ambient = (diffuseIBL / float(samples) * albedo * (1.0 - metallic) * (1.0 - fresnel(ndv, f0)) + specularIBL / float(samples)) * ao * environmentIntensity;
    // KHR_materials_clearcoat layers a dielectric GGX lobe over the base.
    // Fresnel is evaluated using the coat normal and view direction for both
    // the base attenuation and the coating contribution.
    float coatWeight = clamp(clearcoatFactor, 0.0, 1.0);
    if (splitView != 0 && gl_FragCoord.x < screenWidth * 0.5)
    {
        coatWeight = 0.0;
    }
    float coatRoughness = clamp(clearcoatRoughness, 0.045, 1.0);
    float coatNdotV = max(dot(coatNormal, v), 0.0001);
    float coatNdotL = max(dot(coatNormal, l), 0.0);
    float coatFresnel = fresnel(coatNdotV, vec3(0.04)).r;
    float coatD = distribution(max(dot(coatNormal, h), 0.0), coatRoughness);
    float coatG = geometryPart(coatNdotV, coatRoughness) * geometryPart(coatNdotL, coatRoughness);
    float coatDirect = coatD * coatG / max(4.0 * coatNdotV * coatNdotL, 0.0001)
        * coatNdotL * lightIntensity;

    mat3 coatFrame = basis(coatNormal);
    vec3 coatIBL = vec3(0.0);
    float coatAlpha = coatRoughness * coatRoughness;
    for (uint i = 0u; i < samples; ++i)
    {
        vec2 xi = vec2((float(i) + 0.5) / float(samples), radicalInverse(i));
        float phi = 2.0 * PI * xi.y;
        float cosTheta = sqrt((1.0 - xi.x) / (1.0 + (coatAlpha * coatAlpha - 1.0) * xi.x));
        float sinTheta = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
        vec3 halfVector = normalize(coatFrame * vec3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta));
        vec3 sampleLight = reflect(-v, halfVector);
        float sampleNdotL = max(dot(coatNormal, sampleLight), 0.0);
        float coatNdotH = max(dot(coatNormal, halfVector), 0.0001);
        float coatVdotH = max(dot(v, halfVector), 0.0);
        if (sampleNdotL > 0.0 && coatVdotH > 0.0)
        {
            float visibility = geometryPart(coatNdotV, coatRoughness)
                * geometryPart(sampleNdotL, coatRoughness) * coatVdotH
                / max(coatNdotH * coatNdotV, 0.0001);
            coatIBL += environment(sampleLight) * visibility;
        }
    }
    vec3 coatLight = vec3(coatDirect) + coatIBL / float(samples) * environmentIntensity * ao;
    vec3 result = (direct + ambient) * (1.0 - coatWeight * coatFresnel)
        + coatLight * coatWeight * coatFresnel;
    if (displayMode == 1) result = n * 0.5 + 0.5;
    if (displayMode == 2) result = coatNormal * 0.5 + 0.5;
    if (displayMode == 3) result = vec3(coatWeight);
    if (displayMode == 4) result = vec3(coatFresnel);
    if (displayMode == 5) result = coatLight * coatWeight * coatFresnel;
    if (displayMode == 0 || displayMode == 5) result = vec3(1.0) - exp(-result * exposure);
    if (splitView != 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(linearToSRGB(clamp(result, 0.0, 1.0)), 1.0);
}

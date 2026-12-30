#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 projection;
    layout(offset=64) mat4 inverseProjection;
    layout(offset=128) vec3 kernel[64];
    layout(offset=1152) float radius;
    layout(offset=1168) float bias;
    layout(offset=1184) float distanceScale;
    layout(offset=1200) float occlusionScale;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D depthMap;
layout(binding=6) uniform sampler2D normalMap;
layout(binding=7) uniform sampler2D noiseMap;

layout(location=0) out float ao;

vec3 reconstructPosition(vec2 coord, float depth)
{
    vec4 clip = vec4(coord * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 position = inverseProjection * clip;
    return position.xyz / position.w;
}

void main()
{
    float centerDepth = texture(depthMap, uv).r;
    if (centerDepth >= 1.0)
    {
        ao = 1.0;
        return;
    }
    vec3 position = reconstructPosition(uv, centerDepth);
    float viewDepth = max(-position.z, 0.0001);
    vec3 normal = normalize(texture(normalMap, uv).xyz);
    vec2 noiseScale = vec2(textureSize(depthMap, 0)) / 4.0;
    vec2 rotation = texture(noiseMap, uv * noiseScale).rg * 2.0 - 1.0;
    rotation = length(rotation) > 0.001 ? normalize(rotation) : vec2(1.0, 0.0);
    vec3 reference = abs(normal.z) < 0.999 ? vec3(0, 0, 1) : vec3(0, 1, 0);
    vec3 tangent = normalize(cross(reference, normal));
    vec3 bitangent = cross(normal, tangent);
    vec3 rotatedTangent = tangent * rotation.x + bitangent * rotation.y;
    mat3 tbn = mat3(rotatedTangent, cross(normal, rotatedTangent), normal);

    float sum = 0.0;
    for (int i = 0; i < 64; ++i)
    {
        vec3 sampleVector = tbn * kernel[i];
        vec2 projectionScale = vec2(projection[0][0], projection[1][1]) * 0.5;
        vec2 sampleUV = uv + sampleVector.xy * projectionScale * radius / viewDepth;
        if (any(lessThan(sampleUV, vec2(0.0))) || any(greaterThan(sampleUV, vec2(1.0))))
        {
            sum += 1.0;
            continue;
        }
        float neighborDepth = texture(depthMap, sampleUV).r;
        if (neighborDepth >= 1.0)
        {
            sum += 1.0;
            continue;
        }
        float neighborViewDepth = -reconstructPosition(sampleUV, neighborDepth).z;
        float distance = max(viewDepth - neighborViewDepth - bias, 0.0) / distanceScale;
        float occlusion = occlusionScale * max(distance * (2.0 - distance), 0.0);
        sum += 1.0 / (1.0 + occlusion * occlusion);
    }
    ao = clamp(sum / 64.0, 0.0, 1.0);
}

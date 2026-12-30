#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) vec3 lightCenter;
    layout(offset=80) vec2 lightSize;
    layout(offset=96) int drawLight;
    layout(offset=112) vec3 cameraPosition;
    layout(offset=128) vec3 lightColor;
    layout(offset=144) vec3 albedo;
    layout(offset=160) float lightIntensity;
    layout(offset=176) float roughness;
    layout(offset=192) float exposure;
    layout(offset=208) int displayMode;
};


layout(location=0) in vec3 worldPosition;
layout(binding=5) uniform sampler2D ltcMatrix;
layout(binding=6) uniform sampler2D ltcAmplitude;

layout(location=0) out vec4 color;
const float PI = 3.14159265359;

float edgeIntegral(vec3 a, vec3 b)
{
    float cosine = clamp(dot(a, b), -0.999999, 0.999999);
    float theta = acos(cosine);
    return cross(a, b).z * theta / max(sin(theta), 0.00001) / (2.0 * PI);
}

float evaluateLTC(mat3 inverseMatrix, vec3 n, vec3 v, vec3 position)
{
    vec3 tangent = v - n * dot(v, n);
    if (dot(tangent, tangent) < 0.000001) tangent = vec3(1, 0, 0);
    tangent = normalize(tangent);
    vec3 bitangent = cross(n, tangent);
    mat3 transform = inverseMatrix * transpose(mat3(tangent, bitangent, n));
    vec3 corners[4] = vec3[4](
        lightCenter + vec3(-lightSize.x, 0, -lightSize.y) * 0.5,
        lightCenter + vec3(lightSize.x, 0, -lightSize.y) * 0.5,
        lightCenter + vec3(lightSize.x, 0, lightSize.y) * 0.5,
        lightCenter + vec3(-lightSize.x, 0, lightSize.y) * 0.5
    );
    // One-sided light faces downward.
    if (position.y >= lightCenter.y) return 0.0;
    vec3 polygon[5];
    int count = 0;
    for (int i = 0; i < 4; ++i)
    {
        vec3 a = transform * (corners[i] - position);
        vec3 b = transform * (corners[(i + 1) % 4] - position);
        bool insideA = a.z > 0.0;
        bool insideB = b.z > 0.0;
        if (insideA) polygon[count++] = a;
        if (insideA != insideB) polygon[count++] = mix(a, b, a.z / (a.z - b.z));
    }
    if (count < 3) return 0.0;
    float sum = 0.0;
    for (int i = 0; i < count; ++i)
    {
        sum += edgeIntegral(normalize(polygon[i]), normalize(polygon[(i + 1) % count]));
    }
    return abs(sum);
}

void main()
{
    if (drawLight != 0)
    {
        color = vec4(vec3(1.0) - exp(-lightColor * lightIntensity * exposure), 1.0);
        return;
    }
    vec3 n = vec3(0, 1, 0);
    vec3 v = normalize(cameraPosition - worldPosition);
    float ndv = clamp(dot(n, v), 0.0, 1.0);
    vec2 lookup = vec2(roughness, sqrt(1.0 - ndv)) * (63.0 / 64.0) + 0.5 / 64.0;
    vec4 m = texture(ltcMatrix, lookup);
    vec4 amplitude = texture(ltcAmplitude, lookup);
    mat3 inverseMatrix = mat3(vec3(m.x, 0, m.y), vec3(0, 1, 0), vec3(m.z, 0, m.w));
    float diffuse = evaluateLTC(mat3(1.0), n, v, worldPosition);
    float specular = evaluateLTC(inverseMatrix, n, v, worldPosition);
    vec3 f0 = vec3(0.04);
    vec3 spec = specular * (f0 * amplitude.x + (1.0 - f0) * amplitude.y);
    vec3 radiance = (albedo * diffuse + spec) * lightColor * lightIntensity;
    if (displayMode == 1) radiance = albedo * diffuse * lightColor * lightIntensity;
    if (displayMode == 2) radiance = spec * lightColor * lightIntensity;
    color = vec4(vec3(1.0) - exp(-max(radiance, vec3(0)) * exposure), 1.0);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 cameraPosition;
    layout(offset=144) vec3 lightPosition;
    layout(offset=160) float normalStrength;
    layout(offset=176) float screenWidth;
    layout(offset=192) int viewMode;
    layout(offset=208) int showPattern;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec2 uv;

layout(location=2) in vec3 worldNormal;

layout(location=3) in vec3 worldTangent;

layout(location=4) in float tangentSign;
layout(binding=5) uniform sampler2D normalMap;

layout(location=0) out vec4 color;

void main()
{
    vec3 n = normalize(worldNormal);
    vec3 t = normalize(worldTangent - n * dot(worldTangent, n));
    vec3 b = tangentSign * normalize(cross(n, t));
    vec3 sampledNormal = texture(normalMap, uv).rgb * 2.0 - 1.0;
    sampledNormal.xy *= normalStrength;
    vec3 mappedNormal = normalize(mat3(t, b, n) * normalize(sampledNormal));
    bool useMap = viewMode == 2 || (viewMode == 0 && gl_FragCoord.x >= screenWidth * 0.5);
    vec3 shadingNormal = useMap ? mappedNormal : n;
    vec3 l = normalize(lightPosition - worldPosition);
    vec3 v = normalize(cameraPosition - worldPosition);
    vec3 h = normalize(l + v);
    float diffuse = max(dot(shadingNormal, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(shadingNormal, h), 0.0), 32.0) * 0.45 : 0.0;
    vec3 albedo = vec3(0.52, 0.19, 0.075);
    if (showPattern != 0)
    {
        vec2 cell = fract(uv * vec2(4.0, 4.0));
        float mortar = step(min(min(cell.x, 1.0-cell.x), min(cell.y, 1.0-cell.y)), 0.055);
        albedo = mix(albedo, vec3(0.20, 0.18, 0.15), mortar);
    }
    vec3 result = albedo * (0.12 + 0.85 * diffuse) + vec3(specular);
    if (viewMode == 3) result = sampledNormal * 0.5 + 0.5;
    if (viewMode == 4) result = mappedNormal * 0.5 + 0.5;
    if (viewMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(result, 1.0);
}

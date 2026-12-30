#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 transform;
    layout(offset=64) vec2 screenSize;
    layout(offset=80) vec3 eyePosition;
    layout(offset=96) vec3 lightPosition;
    layout(offset=112) vec3 lightColor;
    layout(offset=128) float intensity;
};


layout(binding=5) uniform sampler2D positions;
layout(binding=6) uniform sampler2D albedo;
layout(binding=7) uniform sampler2D normals;

layout(location=0) out vec4 color;
void main() {
    vec2 uv = gl_FragCoord.xy / screenSize;
    vec4 p = texture(positions, uv);
    if (p.a < 0.5) discard;
    vec3 offset = lightPosition - p.xyz;
    float distanceToLight = length(offset);
    vec3 l = offset / max(distanceToLight, 0.0001);
    vec3 n = normalize(texture(normals, uv).xyz);
    vec3 v = normalize(eyePosition - p.xyz);
    float diffuse = max(dot(n, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(reflect(-l, n), v), 0.0), 32.0) * 0.3 : 0.0;
    float attenuation = 1.0 + 0.35 * distanceToLight + 0.44 * distanceToLight * distanceToLight;
    color = vec4((texture(albedo, uv).rgb * diffuse + vec3(specular)) * lightColor * intensity / attenuation, 0.0);
}

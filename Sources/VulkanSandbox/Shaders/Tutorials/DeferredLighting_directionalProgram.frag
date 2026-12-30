#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) vec2 screenSize;
    layout(offset=16) vec3 eyePosition;
};


layout(binding=5) uniform sampler2D positions;
layout(binding=6) uniform sampler2D albedo;
layout(binding=7) uniform sampler2D normals;

layout(location=0) out vec4 color;
void main() {
    vec2 uv = gl_FragCoord.xy / screenSize;
    vec4 p = texture(positions, uv);
    if (p.a < 0.5) discard;
    vec3 n = normalize(texture(normals, uv).xyz);
    vec3 l = normalize(vec3(0.35, 1.0, 0.45));
    vec3 v = normalize(eyePosition - p.xyz);
    float diffuse = max(dot(n, l), 0.0);
    float specular = diffuse > 0.0 ? pow(max(dot(reflect(-l, n), v), 0.0), 32.0) * 0.2 : 0.0;
    color = vec4(texture(albedo, uv).rgb * (0.10 + 0.30 * diffuse) + vec3(specular), 0.0);
}

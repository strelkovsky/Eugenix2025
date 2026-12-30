#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 world;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) bool animated;
    layout(offset=144) vec3 ambient;
    layout(offset=160) vec3 diffuse;
    layout(offset=176) vec3 specular;
    layout(offset=192) bool useExponent;
    layout(offset=208) vec3 eye;
    layout(offset=224) vec3 forward;
    layout(offset=240) int lightMode;
    layout(offset=256) bool showNormals;
    layout(offset=272) bool spots;
    layout(offset=288) vec4 points[2];
    layout(offset=320) vec4 attenuation[2];
};

layout(binding=5) uniform sampler2D diffuseMap;
layout(binding=6) uniform sampler2D exponentMap;

layout(location=0) in vec2 uv;

layout(location=1) in vec3 normal;

layout(location=2) in vec3 worldPos;

layout(location=0) out vec4 color;

vec3 phong(vec3 n, vec3 light, vec3 rgb, float ambientIntensity, float intensity)
{
    vec3 value = ambient * ambientIntensity;
    float cosine = dot(n, light);
    if (cosine > 0.0)
    {
        float exponent = useExponent ? max(texture(exponentMap,uv).r * 255.0,1.0) : 32.0;
        float highlight = max(dot(normalize(eye-worldPos), reflect(-light,n)),0.0);
        value += intensity * (diffuse * cosine + specular * pow(highlight,exponent));
    }
    return value * rgb;
}

vec3 spot(vec3 n, vec3 position, vec3 axis, float degrees, vec3 rgb, float falloff)
{
    vec3 delta = position - worldPos;
    float cutoff = cos(radians(degrees));
    float cone = max(dot(-normalize(delta), axis) - cutoff, 0.0) / (1.0 - cutoff);
    return phong(n,normalize(delta),rgb,0.0,1.0) * cone / (1.0 + falloff * length(delta));
}

void main()
{
    vec3 n = normalize(normal);
    if (showNormals && animated)
    {
        color = vec4(n * 0.5 + 0.5, 1);
        return;
    }
    vec3 sum = vec3(0);
    if (lightMode == 0 || lightMode == 1)
        sum += phong(n,vec3(-1,0,0),vec3(1),0.05,0.3);
    if (lightMode == 0 || lightMode == 2)
    {
        for (int i = 0; i < 2; ++i)
        {
            vec3 delta = points[i].xyz - worldPos;
            float d = length(delta);
            float fade = 1.0 + attenuation[i].x*d + attenuation[i].y*d*d;
            vec3 rgb = i == 0 ? vec3(1) : vec3(1,0,0);
            sum += phong(n,normalize(delta),rgb,points[i].w,1.0) / fade;
        }
    }
    if (spots && (lightMode == 0 || lightMode == 3))
    {
        sum += spot(n, eye, forward, 20.0, vec3(1,0,0), 0.01);
        sum += spot(n, vec3(0,1,0), vec3(0,-1,0), 30.0, vec3(0,0,1), 0.03);
    }
    color = vec4(texture(diffuseMap,uv).rgb * sum,1.0);
}

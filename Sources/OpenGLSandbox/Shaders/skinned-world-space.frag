/*
У точечного источника света есть две основные характеристики. 
В отличие от направленного источника, у него есть положение в пространстве. Это означает, что свет
распространяется равномерно во всех направлениях, и нам нужно будет вычислять вектор направления для 
каждого пикселя отдельно.
Кроме того, точечные источники света искуственные, поэтому их интенсивность уменьшается по мере удаления
от источника. Это явление называется затуханием света (light attenuation), и нам нужно будет рассчитать
коэффициент затухания, чтобы имитировать поведение точечных источников света.
В реальном мире затухание света подчиняется закону обратных квадратов.

Уникальность прожектора заключается в том, что он имеет определенное направление.

*/

#version 460

const int MAX_POINT_LIGHTS = 2;
const int MAX_SPOT_LIGHTS = 2;

in vec2 TexCoord0;
in vec3 Normal0;
in vec3 FragPos0;
flat in ivec4 BoneIDs0;
in vec4 Weights0;

out vec4 FragColor;

struct BaseLight
{
    vec3 Color;
    float AmbientIntensity;
    float DiffuseIntensity;
};

struct DirectionalLight
{
    BaseLight Base;
    vec3 Direction;
};

struct Attenuation
{
    float Constant;
    float Linear;
    float Exp;
};

struct PointLight
{
    BaseLight Base;
    vec3 WorldPos;
    Attenuation Atten;
};

struct SpotLight
{
    PointLight Base;
    vec3 Direction;
    float Cutoff; // косинус угла, а не сам угол
};

struct Material
{
    vec3 AmbientColor;
    vec3 DiffuseColor;
    vec3 SpecularColor;
    float Shininess;
};

uniform DirectionalLight gDirectionalLight;

uniform int gNumPointLights;
uniform PointLight gPointLights[MAX_POINT_LIGHTS];

uniform int gNumSpotLights;
uniform SpotLight gSpotLights[MAX_SPOT_LIGHTS];

uniform Material gMaterial;
uniform sampler2D gSampler;
uniform sampler2D gSamplerSpecularExponent;
uniform bool gHasDiffuseTexture;
uniform bool gHasSpecularExponent;
uniform bool gDebugNormals;
uniform vec3 gViewPos;

// возвращает вклад в цвет от данного источника света.
vec4 CalcLightInternal(BaseLight light, vec3 lightDir, vec3 normal, vec3 viewDir)
{
    vec4 ambientColor = vec4(light.Color, 1.0f) *
                        light.AmbientIntensity *
                        vec4(gMaterial.AmbientColor, 1.0f);

    float diffuseFactor = max(dot(normal, lightDir), 0.0);

    vec4 diffuseColor = vec4(0);
    vec4 specularColor = vec4(0);

    if (diffuseFactor > 0.0) 
    {
        diffuseColor = vec4(light.Color, 1.0) *
                       light.DiffuseIntensity *
                       vec4(gMaterial.DiffuseColor, 1.0) *
                       diffuseFactor;

        vec3 reflectDir = normalize(reflect(-lightDir, normal));
        float specFactor = max(dot(viewDir, reflectDir), 0.0);

        if (specFactor > 0.0) 
        {
            // Это старый, но рабочий подход. 
            // Просто имей в виду, что часто specular map хранит интенсивность, а exponent задают отдельно.
            // Но если у тебя именно gloss/shininess map, то ок.
            float specularExponent = gHasSpecularExponent
                ? max(texture(gSamplerSpecularExponent, TexCoord0).r * 255.0, 1.0)
                : max(gMaterial.Shininess, 1.0);
            specFactor = pow(specFactor, specularExponent);

            specularColor = vec4(light.Color, 1.0f) *
                            light.DiffuseIntensity * // using the diffuse intensity for diffuse/specular
                            vec4(gMaterial.SpecularColor, 1.0f) *
                            specFactor;
        }
    }

    return ambientColor + diffuseColor + specularColor;
}

vec4 CalcDirectionalLight(vec3 normal, vec3 viewDir)
{
    vec3 ligthDir = normalize(-gDirectionalLight.Direction);
    return CalcLightInternal(gDirectionalLight.Base, ligthDir, normal, viewDir);
}

vec4 CalcPointLight(PointLight light, vec3 normal, vec3 fragPos, vec3 viewDir)
{
    vec3 lightVec = light.WorldPos - fragPos;
    float dist = length(lightVec);
    vec3 lightDir = normalize(lightVec);

    vec4 color = CalcLightInternal(light.Base, lightDir, normal, viewDir);

    float attenuation =  light.Atten.Constant +
                         light.Atten.Linear * dist +
                         light.Atten.Exp * dist * dist;

    return color / attenuation;
}

vec4 CalcSpotLight(SpotLight light, vec3 normal, vec3 fragPos, vec3 viewDir)
{
    vec3 lightToPixel = normalize(fragPos - light.Base.WorldPos);
    float spotFactor = dot(lightToPixel, normalize(light.Direction));
        
    if (spotFactor > light.Cutoff) 
    {
        vec4 color = CalcPointLight(light.Base, normal, fragPos, viewDir);

        float spotIntensity = 1.0 - (1.0 - spotFactor)/(1.0 - light.Cutoff);
        return color * spotIntensity;
    }

    return vec4(0.0);
}

void main()
{
    vec3 normal = normalize(Normal0);
    if (gDebugNormals)
    {
        FragColor = vec4(normal * 0.5 + 0.5, 1.0);
        return;
    }
    vec3 viewDir = normalize(gViewPos - FragPos0);

    vec4 totalLight = CalcDirectionalLight(normal, viewDir);

    for (int i = 0 ; i < gNumPointLights ; i++) 
    {
        totalLight += CalcPointLight(gPointLights[i], normal, FragPos0, viewDir);
    }

    for (int i = 0 ;i < gNumSpotLights ;i++) 
    {
        totalLight += CalcSpotLight(gSpotLights[i], normal, FragPos0, viewDir);
    }

    vec4 albedo = gHasDiffuseTexture ? texture(gSampler, TexCoord0) : vec4(1.0);
    FragColor = albedo * totalLight;
}

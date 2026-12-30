#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 viewProjection;
    layout(offset=64) mat4 model;
    layout(offset=128) vec3 cameraPosition;
    layout(offset=144) float ior;
    layout(offset=160) int displayMode;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;
layout(binding=5) uniform samplerCube environment;

layout(location=0) out vec4 color;

void main()
{
    vec3 incident = normalize(worldPosition - cameraPosition);
    vec3 outwardNormal = normalize(worldNormal);
    bool entering = dot(incident, outwardNormal) < 0.0;
    vec3 normal = entering ? outwardNormal : -outwardNormal;
    float eta = entering ? 1.0 / ior : ior;
    float cosTheta = clamp(dot(-incident, normal), 0.0, 1.0);

    vec3 reflected = reflect(incident, normal);
    vec3 refracted = refract(incident, normal, eta);
    bool totalInternalReflection = dot(refracted, refracted) < 0.000001;
    float f0 = (1.0 - ior) / (1.0 + ior);
    f0 *= f0;
    // Equal media have no interface reflection, including at grazing angles.
    float fresnel = abs(ior - 1.0) < 0.0001
        ? 0.0
        : f0 + (1.0 - f0) * pow(1.0 - cosTheta, 5.0);
    if (totalInternalReflection)
    {
        fresnel = 1.0;
    }

    vec3 reflection = texture(environment, reflected).rgb;
    // refract returns zero on total internal reflection; never sample that direction.
    vec3 refraction = totalInternalReflection ? reflection : texture(environment, refracted).rgb;
    vec3 result = mix(refraction, reflection, fresnel);
    if (displayMode == 1) result = reflection;
    if (displayMode == 2) result = refraction;
    if (displayMode == 3) result = vec3(fresnel);
    color = vec4(result, 1.0);
}

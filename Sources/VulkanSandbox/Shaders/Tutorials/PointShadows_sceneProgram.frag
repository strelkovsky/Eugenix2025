#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 lightPosition;
    layout(offset=144) vec3 tint;
    layout(offset=160) float farPlane;
    layout(offset=176) float bias;
    layout(offset=192) float pcfRadius;
    layout(offset=208) float screenWidth;
    layout(offset=224) int shadowsEnabled;
    layout(offset=240) int usePCF;
    layout(offset=256) int viewMode;
    layout(offset=272) int marker;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;
layout(binding=5) uniform samplerCube depthCube;

layout(location=0) out vec4 color;

const vec3 offsets[20] = vec3[20](
    vec3(1,1,1), vec3(1,-1,1), vec3(-1,-1,1), vec3(-1,1,1),
    vec3(1,1,-1), vec3(1,-1,-1), vec3(-1,-1,-1), vec3(-1,1,-1),
    vec3(1,1,0), vec3(1,-1,0), vec3(-1,-1,0), vec3(-1,1,0),
    vec3(1,0,1), vec3(-1,0,1), vec3(1,0,-1), vec3(-1,0,-1),
    vec3(0,1,1), vec3(0,-1,1), vec3(0,-1,-1), vec3(0,1,-1)
);

void main()
{
    if (marker != 0)
    {
        color = vec4(1.0, 0.8, 0.3, 1.0);
        return;
    }

    vec3 fromLight = worldPosition - lightPosition;
    float distance = length(fromLight);
    vec3 toLight = -fromLight / max(distance, 0.0001);
    vec3 n = normalize(worldNormal);
    float diffuse = max(dot(n, toLight), 0.0);
    float hardVisibility = 1.0;
    float softVisibility = 1.0;
    if (shadowsEnabled != 0 && distance > 0.0001 && distance < farPlane)
    {
        float storedDistance = texture(depthCube, fromLight).r * farPlane;
        hardVisibility = distance - bias <= storedDistance ? 1.0 : 0.0;
        softVisibility = 0.0;
        for (int i = 0; i < 20; ++i)
        {
            vec3 sampleDirection = fromLight + offsets[i] * pcfRadius;
            // Avoid an undefined zero cubemap direction near the light.
            if (dot(sampleDirection, sampleDirection) < 0.00000001)
            {
                softVisibility += hardVisibility;
                continue;
            }
            float closest = texture(depthCube, sampleDirection).r * farPlane;
            softVisibility += distance - bias <= closest ? 1.0 : 0.0;
        }
        softVisibility /= 20.0;
    }
    bool soft = usePCF != 0;
    if (viewMode == 2)
    {
        soft = gl_FragCoord.x >= screenWidth * 0.5;
    }
    float visibility = soft ? softVisibility : hardVisibility;
    float attenuation = 1.0 / (1.0 + 0.10 * distance + 0.055 * distance * distance);
    vec3 result = tint * (0.12 + visibility * diffuse * attenuation * 2.2);
    if (viewMode == 1) result = vec3(visibility);
    if (viewMode == 2 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(result, 1.0);
}

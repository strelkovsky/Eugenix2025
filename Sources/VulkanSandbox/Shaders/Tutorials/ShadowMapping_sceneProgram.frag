#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) mat4 lightViewProjection;
    layout(offset=192) vec3 lightDirection;
    layout(offset=208) vec3 tint;
    layout(offset=224) float depthBias;
    layout(offset=240) float pcfRadius;
    layout(offset=256) float screenWidth;
    layout(offset=272) int slopeBias;
    layout(offset=288) int usePCF;
    layout(offset=304) int viewMode;
};


layout(location=0) in vec3 worldPos;

layout(location=1) in vec3 worldNormal;

layout(location=2) in vec4 lightClip;
layout(binding=5) uniform sampler2DShadow shadowMap;

layout(location=0) out vec4 color;

void main()
{
    vec3 n = normalize(worldNormal);
    float ndl = max(dot(n, lightDirection), 0.0);
    vec3 coords = lightClip.xyz / lightClip.w * 0.5 + 0.5;
    bool inside = all(greaterThanEqual(coords, vec3(0.0))) && all(lessThanEqual(coords, vec3(1.0)));
    float hardVisibility = 1.0;
    float softVisibility = 1.0;
    if (inside)
    {
        float bias = depthBias * (slopeBias != 0 ? 1.0 + 2.0 * (1.0 - ndl) : 1.0);
        float reference = coords.z - bias;
        hardVisibility = texture(shadowMap, vec3(coords.xy, reference));
        vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
        softVisibility = 0.0;
        for (int y = -1; y <= 1; ++y)
        {
            for (int x = -1; x <= 1; ++x)
            {
                vec2 offset = vec2(x, y) * texel * pcfRadius;
                softVisibility += texture(shadowMap, vec3(coords.xy + offset, reference));
            }
        }
        softVisibility /= 9.0;
    }
    bool useSoft = usePCF != 0;
    if (viewMode == 3)
    {
        useSoft = gl_FragCoord.x >= screenWidth * 0.5;
    }
    float visibility = useSoft ? softVisibility : hardVisibility;
    vec3 result = tint * (0.18 + 0.82 * ndl * visibility);
    if (viewMode == 1) result = vec3(visibility);
    if (viewMode == 2 && !inside) result = mix(result, vec3(1.0, 0.05, 0.7), 0.7);
    if (viewMode == 3 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0) result = vec3(1.0);
    color = vec4(result, 1.0);
}

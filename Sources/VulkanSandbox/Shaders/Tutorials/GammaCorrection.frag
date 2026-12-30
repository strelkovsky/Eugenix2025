#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) float lightIntensity;
    layout(offset=144) float screenWidth;
    layout(offset=160) int attenuationMode;
    layout(offset=176) int viewMode;
    layout(offset=192) int errorMode;
    layout(offset=208) int unlit;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=2) in vec2 uv;
layout(binding=5) uniform sampler2D srgbAlbedo;
layout(binding=6) uniform sampler2D rawAlbedo;

layout(location=0) out vec4 color;

vec3 linearToSRGB(vec3 value)
{
    value = max(value, vec3(0.0));
    vec3 low = value * 12.92;
    vec3 high = 1.055 * pow(value, vec3(1.0 / 2.4)) - 0.055;
    return mix(high, low, lessThanEqual(value, vec3(0.0031308)));
}

void main()
{
    if (unlit != 0)
    {
        color = vec4(linearToSRGB(vec3(1.0, 0.72, 0.30)), 1.0);
        return;
    }

    vec3 n = normalize(worldNormal);
    const vec3 lights[4] = vec3[4](
        vec3(-3.0, 0.7, 0.0), vec3(-1.0, 0.7, 0.0),
        vec3(1.0, 0.7, 0.0), vec3(3.0, 0.7, 0.0)
    );
    const float brightness[4] = float[4](0.45, 0.8, 1.2, 1.7);
    float illumination = 0.045;
    for (int i = 0; i < 4; ++i)
    {
        vec3 delta = lights[i] - worldPosition;
        float distanceSquared = max(dot(delta, delta), 0.0001);
        float distance = sqrt(distanceSquared);
        float diffuse = max(dot(n, delta / distance), 0.0);
        float falloff = attenuationMode == 0 ? 1.0 / (1.0 + distanceSquared) : 1.0 / (1.0 + distance);
        illumination += brightness[i] * lightIntensity * diffuse * falloff;
    }

    // Both textures contain identical bytes: the sRGB internal format decodes
    // RGB to linear on sampling; RGBA8 returns the encoded values unchanged.
    vec3 decodedAlbedo = texture(srgbAlbedo, uv * 5.0).rgb;
    vec3 encodedAlbedo = texture(rawAlbedo, uv * 5.0).rgb;
    vec3 correctLinear = clamp(decodedAlbedo * illumination, 0.0, 1.0);
    vec3 encodedLight = clamp(encodedAlbedo * illumination, 0.0, 1.0);
    vec3 correct = linearToSRGB(correctLinear);
    vec3 incorrect;
    if (errorMode == 0) incorrect = encodedLight;
    else if (errorMode == 1) incorrect = linearToSRGB(encodedLight);
    else if (errorMode == 2) incorrect = correctLinear;
    else incorrect = linearToSRGB(correct);

    bool showIncorrect = viewMode == 2 || (viewMode == 0 && gl_FragCoord.x < screenWidth * 0.5);
    vec3 result = showIncorrect ? incorrect : correct;
    if (viewMode == 3)
    {
        result = clamp(abs(correct - incorrect) * 3.0, 0.0, 1.0);
    }
    if (viewMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    // This is already encoded; GL_FRAMEBUFFER_SRGB is disabled during drawing.
    color = vec4(result, 1.0);
}

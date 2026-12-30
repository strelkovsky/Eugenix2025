#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) vec3 cameraPosition;
    layout(offset=144) vec3 lightPosition;
    layout(offset=160) float phongExponent;
    layout(offset=176) float blinnMultiplier;
    layout(offset=192) float specularStrength;
    layout(offset=208) float screenWidth;
    layout(offset=224) int viewMode;
    layout(offset=240) int specularOnly;
    layout(offset=256) int showPattern;
    layout(offset=272) int unlit;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=0) out vec4 color;

void main()
{
    if (unlit != 0)
    {
        color = vec4(1.0, 0.9, 0.5, 1.0);
        return;
    }

    vec3 n = normalize(worldNormal);
    vec3 l = normalize(lightPosition - worldPosition);
    vec3 v = normalize(cameraPosition - worldPosition);
    vec3 halfSum = l + v;
    vec3 h = halfSum * inversesqrt(max(dot(halfSum, halfSum), 0.000001));
    vec3 r = reflect(-l, n);
    float ndl = max(dot(n, l), 0.0);
    float ndv = max(dot(n, v), 0.0);
    float rv = dot(r, v);
    float phong = 0.0;
    float blinn = 0.0;
    if (ndl > 0.0 && ndv > 0.0)
    {
        phong = pow(max(rv, 0.0), phongExponent);
        blinn = pow(max(dot(n, h), 0.0), phongExponent * blinnMultiplier);
    }

    vec3 albedo = vec3(0.32, 0.19, 0.09);
    if (showPattern != 0)
    {
        // A procedural floor pattern keeps this lesson independent of assets.
        vec2 tile = floor(worldPosition.xz * 1.6);
        float alternating = mod(tile.x + tile.y, 2.0);
        float grain = 0.90 + 0.10 * sin(worldPosition.x * 32.0 + sin(worldPosition.z * 5.0));
        albedo *= mix(0.76, 1.15, alternating) * grain;
    }
    vec3 base = specularOnly != 0 ? vec3(0.0) : albedo * (0.10 + 0.60 * ndl);
    bool useBlinn = viewMode == 2 || (viewMode == 0 && gl_FragCoord.x >= screenWidth * 0.5);
    float specular = useBlinn ? blinn : phong;
    vec3 result = base + vec3(specular * specularStrength);
    if (viewMode == 3)
    {
        result = vec3(abs(phong - blinn) * specularStrength);
    }
    if (viewMode == 4)
    {
        // Red: light and view are above the surface but R dot V <= 0.
        bool clipped = ndl > 0.0 && ndv > 0.0 && rv <= 0.0;
        result = clipped ? vec3(0.95, 0.06, 0.03) : base;
    }
    if (viewMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    // The sandbox enables GL_FRAMEBUFFER_SRGB for the default framebuffer.
    color = vec4(result, 1.0);
}

#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 model;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) mat4 projectorViewProjection;
    layout(offset=192) vec3 projectorPosition;
    layout(offset=208) vec3 tint;
    layout(offset=224) float intensity;
    layout(offset=240) float depthBias;
    layout(offset=256) int projectionEnabled;
    layout(offset=272) int useOcclusion;
    layout(offset=288) int displayMode;
    layout(offset=304) int splitView;
    layout(offset=320) float screenWidth;
};


layout(location=0) in vec3 worldPosition;

layout(location=1) in vec3 worldNormal;

layout(location=2) in vec4 projectorClip;
layout(binding=5) uniform sampler2D projectedTexture;
layout(binding=6) uniform sampler2DShadow projectorDepth;

layout(location=0) out vec4 color;

void main()
{
    vec3 n = normalize(worldNormal);
    vec3 toProjector = normalize(projectorPosition - worldPosition);
    float incidence = max(dot(n, toProjector), 0.0);
    vec3 base = tint * (0.18 + 0.30 * max(dot(n, normalize(vec3(0.5, 1.0, 0.7))), 0.0));
    vec3 projection = vec3(0.0);
    vec2 uv = vec2(0.0);
    float inside = 0.0;
    float visible = 0.0;
    // Derivatives must be evaluated before the non-uniform frustum branch.
    vec2 derivativeUV = projectorClip.xy / max(abs(projectorClip.w), 0.00001) * 0.5 + 0.5;
    vec2 uvDx = dFdx(derivativeUV);
    vec2 uvDy = dFdy(derivativeUV);

    // Clip against all six planes before using texture coordinates. w <= 0
    // represents points behind a perspective projector.
    if (projectorClip.w > 0.0)
    {
        vec3 ndc = projectorClip.xyz / projectorClip.w;
        if (all(lessThanEqual(abs(ndc), vec3(1.0))))
        {
            vec3 coords = ndc * 0.5 + 0.5;
            uv = coords.xy;
            inside = 1.0;
            visible = 1.0;
            if (useOcclusion != 0)
            {
                float bias = depthBias * (1.0 + 2.0 * (1.0 - incidence));
                visible = texture(projectorDepth, vec3(uv, coords.z - bias));
            }
            projection = textureGrad(projectedTexture, uv, uvDx, uvDy).rgb * intensity * incidence * visible;
        }
    }

    bool enabled = projectionEnabled != 0 && (splitView == 0 || gl_FragCoord.x >= screenWidth * 0.5);
    vec3 result = base + (enabled ? projection * tint : vec3(0.0));
    if (displayMode == 1) result = inside > 0.0 ? vec3(uv, 0.0) : vec3(0.0);
    if (displayMode == 2) result = vec3(inside);
    if (displayMode == 3) result = vec3(inside * visible);
    if (splitView != 0 && displayMode == 0 && abs(gl_FragCoord.x - screenWidth * 0.5) < 1.0)
    {
        result = vec3(1.0);
    }
    // The default framebuffer uses GL_FRAMEBUFFER_SRGB, so write linear RGB.
    color = vec4(result, 1.0);
}

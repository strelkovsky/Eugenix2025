#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 inverseProjection;
    layout(offset=64) mat4 inverseView;
    layout(offset=128) int displayMode;
};


layout(location=0) in vec2 uv;
layout(binding=5) uniform sampler2D panorama;
layout(binding=6) uniform samplerCube environment;

layout(location=0) out vec4 color;

const float pi = 3.14159265358979323846;

void main()
{
    vec4 viewPoint = inverseProjection * vec4(uv * 2.0 - 1.0, 1.0, 1.0);
    vec3 ray = normalize(mat3(inverseView) * (viewPoint.xyz / viewPoint.w));
    vec2 panoramaUV = vec2(atan(ray.z, ray.x) / (2.0 * pi) + 0.5,
                           asin(clamp(ray.y, -1.0, 1.0)) / pi + 0.5);
    vec3 directColor = texture(panorama, panoramaUV).rgb;
    vec3 cubeColor = texture(environment, ray).rgb;

    if (displayMode == 0)
    {
        color = vec4(uv.x < 0.5 ? directColor : cubeColor, 1.0);
        if (abs(uv.x - 0.5) < 0.001)
        {
            color = vec4(1.0);
        }
    }
    else
    {
        color = vec4(displayMode == 1 ? directColor : cubeColor, 1.0);
    }
}

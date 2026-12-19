#version 460
#include "Bistro.glsl"
#include "BistroLights.glsl"
#include "BistroCloudLayer.glsl"

layout(early_fragment_tests) in;
layout(binding = 5) uniform sampler2D skyView;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

void main()
{
    vec3 ray = normalize(worldPosition(uv, .5) - eye.xyz);
    vec2 horizontal = ray.xz / max(length(ray.xz), 1e-6);
    float cosine = clamp(dot(horizontal, normalize(sun.xz)), -1.0, 1.0);
    vec2 st = vec2(acos(cosine) / 3.14159265, sqrt(max(ray.y, 0.0)));
    vec2 size = vec2(textureSize(skyView, 0));
    vec3 light = textureLod(skyView, (st * (size - 1.0) + .5) / size, 0.0).rgb;
    vec3 ground = night() ? vec3(.012, .01, .01) : vec3(.29, .20, .14);
    light = mix(ground, light, smoothstep(-.25, 0.0, ray.y));

    if (weather.y > 0.0)
    {
        vec3 cloud = night() ? vec3(.026, .04, .072) : vec3(.31, .39, .48);
        light = mix(light, cloud * (1.3 - .6 * max(ray.y, 0.0)), .76 * weather.y);
    }

    vec3 discLight = vec3(0);
    if (settings.w == 0.0 && weather.y == 0.0)
    {
        // Angular radius 0.266 degrees. Limit disc radiance for Bistro's fixed exposure and bloom.
        float distanceToSun = length(ray - sun.xyz);
        float edge = max(fwidth(distanceToSun) * .5, 1e-5);
        vec3 disc = night() ? vec3(4.0, 4.6, 5.0) : solarIrradiance() * 6.0;
        discLight = disc * (1.0 - smoothstep(.00465 - edge, .00465 + edge, distanceToSun));
    }
    color = vec4(clouds.x > 0.0 ? cloudLayer(light, ray, discLight) : light + discLight, 1);
}

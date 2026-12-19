#version 460
#include "Bistro.glsl"
#include "BistroLights.glsl"

// Clear atmosphere, distances in kilometres. The observer stays at street level.
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

const float planet = 6360.0;
const float top = planet + 100.0;
const float pi = 3.14159265;

float exitDistance(vec3 p, vec3 ray)
{
    float b = dot(p, ray);
    return sqrt(b * b + (top * top - dot(p, p))) - b;
}

vec2 density(vec3 p)
{
    float height = max(length(p) - planet, 0.0);
    return exp(-height / scaleHeights);
}

vec3 extinction(vec2 column)
{
    return rayleigh * column.x + mieExtinction * column.y;
}

// Shorter segments near the ground resolve the dense aerosol layer at grazing angles.
vec3 toSun(vec3 p)
{
    float limit = exitDistance(p, sun.xyz);
    float start = 0.0;
    vec2 column = vec2(0);
    for (int i = 1; i <= 16; ++i)
    {
        float t = float(i) / 16.0;
        float end = limit * t * t;
        column += density(p + sun.xyz * (.5 * (start + end))) * (end - start);
        start = end;
    }
    return exp(-extinction(column));
}

void main()
{
    // Mirror about the solar meridian. Square the vertical coordinate for extra horizon detail.
    vec2 st = (gl_FragCoord.xy - .5) / (settings.xy - 1.0);
    float y = st.y * st.y;
    vec2 axis = normalize(sun.xz);
    vec2 azimuth = axis * cos(pi * st.x) + vec2(-axis.y, axis.x) * sin(pi * st.x);
    vec3 ray = vec3(0, y, 0);
    ray.xz = azimuth * sqrt(max(1.0 - y * y, 0.0));
    float mu = clamp(dot(ray, sun.xyz), -1.0, 1.0);
    float molecular = 3.0 * (1.0 + mu * mu) / (16.0 * pi);
    const float g = .76;
    float aerosol = (1.0 - g * g) / (4.0 * pi * pow(1.0 + g * g - 2.0 * g * mu, 1.5));

    vec3 origin = vec3(0, planet + .002, 0);
    float limit = exitDistance(origin, ray);
    vec3 transmission = vec3(1);
    vec3 radiance = vec3(0);
    float start = 0.0;
    for (int i = 1; i <= 40; ++i)
    {
        float t = float(i) / 40.0;
        float end = limit * t * t;
        vec3 p = origin + ray * (.5 * (start + end));
        vec2 rho = density(p);
        vec3 sigma = extinction(rho);
        vec3 stepT = exp(-sigma * (end - start));
        vec3 scatter = molecular * rayleigh * rho.x + aerosol * mieScattering * rho.y;
        radiance += transmission * toSun(p) * scatter * (1.0 - stepT) / max(sigma, vec3(1e-9));
        transmission *= stepT;
        start = end;
    }
    // Bistro's HDR scale for indirect light. The solar disc belongs only to the camera.
    if (night())
    {
        // Cold single scattering around the moon and a warmer urban horizon.
        vec3 city = vec3(.055, .036, .032) * exp(-6.0 * y);
        color = vec4(city + vec3(.011, .024, .044) + radiance * vec3(.85, 1.45, 2.15), 1);
    }
    else
        color = vec4(radiance * vec3(19, 20, 21), 1);
}

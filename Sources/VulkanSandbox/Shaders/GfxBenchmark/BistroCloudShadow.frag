#version 460
#include "Bistro.glsl"
#include "BistroClouds.glsl"
#include "BistroCloudDensity.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out float transmission;

void main()
{
    // One texel represents a column parallel to the incoming light. Evaluate it
    // in the noise field's moving frame so wind only shifts the lookup at runtime.
    vec3 origin = transpose(cloudLightBasis()) * ((uv - .5) * shafts.w + shafts.yz);
    vec3 entry = origin + sun.xyz * ((cloudBase - origin.y) / sun.y);
    int count = sun.y < .25 ? 96 : 32;
    float ds = cloudDepth / (sun.y * float(count));
    // Approximate forward scattering in the long grazing columns with a
    // reduced transport coefficient. Keep optically thick banks opaque.
    float sigma = clouds.w * mix(.18, 1.0, smoothstep(.08, .68, sun.y));
    float tau = 0.0;
    for (int i = 0; i < count; ++i)
    {
        vec3 p = entry + sun.xyz * ((float(i) + .5) * ds);
        tau += cloudDensity(p, true) * ds * sigma;
        if (tau > 8.0)
            break;
    }
    transmission = exp(-tau);
}

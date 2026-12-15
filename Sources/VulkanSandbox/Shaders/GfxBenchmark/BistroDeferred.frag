#version 460
#include "Bistro.glsl"
#include "BistroGBuffer.glsl"
#include "BistroLighting.glsl"

#include "BistroDeferred.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 radiance;

void main()
{
    radiance = resolveBistro(ivec2(gl_FragCoord.xy), uv);
}

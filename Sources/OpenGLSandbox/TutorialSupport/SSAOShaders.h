#pragma once

#include <string_view>

namespace Eugenix::Tutorial::SSAOShaders
{
    inline constexpr std::string_view screenVertex = R"glsl(
#version 460 core
out vec2 uv;
void main() {
    vec2 p=vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    uv=p; gl_Position=vec4(p*2.0-1.0,0,1);
}
)glsl";

    inline constexpr std::string_view depthGeometryVertex = R"glsl(
#version 460 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
uniform mat4 model, view, projection;
out vec3 viewNormal;
void main() {
    mat4 mv=view*model;
    vec4 p=mv*vec4(position,1.0);
    viewNormal=transpose(inverse(mat3(mv)))*normal;
    gl_Position=projection*p;
}
)glsl";

    inline constexpr std::string_view depthGeometryFragment = R"glsl(
#version 460 core
in vec3 viewNormal;
uniform vec3 tint;
layout(location=0) out vec4 normalOut;
layout(location=1) out vec4 colorOut;
void main() {
    normalOut=vec4(normalize(viewNormal),1.0);
    colorOut=vec4(tint,1.0);
}
)glsl";

    inline constexpr std::string_view depthBlurFragment = R"glsl(
#version 460 core
in vec2 uv;
uniform sampler2D aoTexture, depthMap, normals;
uniform mat4 inverseProjection;
uniform float radius;
out float ao;
vec3 reconstructPosition(vec2 coord, float depth) {
    vec4 clip=vec4(coord*2.0-1.0,depth*2.0-1.0,1.0);
    vec4 p=inverseProjection*clip;
    return p.xyz/p.w;
}
void main() {
    float depth=texture(depthMap,uv).r;
    if (depth>=1.0) { ao=1.0; return; }
    float centerZ=reconstructPosition(uv,depth).z;
    vec3 n=normalize(texture(normals,uv).xyz);
    vec2 texel=1.0/vec2(textureSize(aoTexture,0));
    float sum=0.0, total=0.0;
    for (int y=-2;y<=2;++y) for (int x=-2;x<=2;++x) {
        vec2 coord=uv+vec2(x,y)*texel;
        if (any(lessThan(coord,vec2(0))) || any(greaterThan(coord,vec2(1)))) continue;
        float neighborDepth=texture(depthMap,coord).r;
        if (neighborDepth>=1.0) continue;
        float neighborZ=reconstructPosition(coord,neighborDepth).z;
        vec3 nn=normalize(texture(normals,coord).xyz);
        float weight=exp(-0.25*float(x*x+y*y))*exp(-abs(centerZ-neighborZ)*8.0/max(radius,0.001))*pow(max(dot(n,nn),0.0),8.0);
        sum+=texture(aoTexture,coord).r*weight; total+=weight;
    }
    ao=total>0.0 ? sum/total : 1.0;
}
)glsl";
}

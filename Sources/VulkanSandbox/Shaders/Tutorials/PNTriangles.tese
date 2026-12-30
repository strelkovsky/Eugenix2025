#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) float tessLevel;
    layout(offset=16) mat4 world;
    layout(offset=80) mat4 viewProjection;
    layout(offset=144) int pnEnabled;
    layout(offset=160) vec3 objectColor;
    layout(offset=176) int wireframePass;
};


layout(triangles, equal_spacing, ccw) in;
layout(location=0) in vec3 normalTC[];
layout(location=1) patch in vec3 b210;
layout(location=2) patch in vec3 b120;
layout(location=3) patch in vec3 b021;
layout(location=4) patch in vec3 b012;
layout(location=5) patch in vec3 b102;
layout(location=6) patch in vec3 b201;
layout(location=7) patch in vec3 b111;

layout(location=1) out vec3 worldPosition;

layout(location=2) out vec3 worldNormal;
void projectVertex() {
    float u = gl_TessCoord.x, v = gl_TessCoord.y, w = gl_TessCoord.z;
    vec3 a = gl_in[0].gl_Position.xyz, b = gl_in[1].gl_Position.xyz, c = gl_in[2].gl_Position.xyz;
    vec3 p = a*u + b*v + c*w;
    if (pnEnabled != 0) {
        p = a*u*u*u + b*v*v*v + c*w*w*w
          + 3.0 * (b210*u*u*v + b120*u*v*v + b021*v*v*w
                 + b012*v*w*w + b102*u*w*w + b201*u*u*w)
          + 6.0 * b111*u*v*w;
    }
    vec3 n = normalize(normalTC[0]*u + normalTC[1]*v + normalTC[2]*w);
    vec4 worldPoint = world * vec4(p, 1.0);
    worldPosition = worldPoint.xyz;
    worldNormal = transpose(inverse(mat3(world))) * n;
    gl_Position = viewProjection * worldPoint;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

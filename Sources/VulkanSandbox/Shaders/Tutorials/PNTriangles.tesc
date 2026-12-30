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


layout(vertices = 3) out;
layout(location=0) in vec3 normalVS[];
layout(location=0) out vec3 normalTC[];
layout(location=1) patch out vec3 b210;
layout(location=2) patch out vec3 b120;
layout(location=3) patch out vec3 b021;
layout(location=4) patch out vec3 b012;
layout(location=5) patch out vec3 b102;
layout(location=6) patch out vec3 b201;
layout(location=7) patch out vec3 b111;

vec3 edgePoint(vec3 a, vec3 b, vec3 normal) {
    vec3 p = (2.0 * a + b) / 3.0;
    return p - dot(p - a, normalize(normal)) * normalize(normal);
}
void main() {
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;
    normalTC[gl_InvocationID] = normalVS[gl_InvocationID];
    if (gl_InvocationID == 0) {
        vec3 a = gl_in[0].gl_Position.xyz, b = gl_in[1].gl_Position.xyz, c = gl_in[2].gl_Position.xyz;
        b210 = edgePoint(a, b, normalVS[0]); b120 = edgePoint(b, a, normalVS[1]);
        b021 = edgePoint(b, c, normalVS[1]); b012 = edgePoint(c, b, normalVS[2]);
        b102 = edgePoint(c, a, normalVS[2]); b201 = edgePoint(a, c, normalVS[0]);
        vec3 edgeCenter = (b210 + b120 + b021 + b012 + b102 + b201) / 6.0;
        vec3 triangleCenter = (a + b + c) / 3.0;
        b111 = edgeCenter + (edgeCenter - triangleCenter) * 0.5;
        gl_TessLevelOuter[0] = tessLevel;
        gl_TessLevelOuter[1] = tessLevel;
        gl_TessLevelOuter[2] = tessLevel;
        gl_TessLevelInner[0] = tessLevel;
    }
}

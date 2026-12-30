#version 460
layout(std140,binding=0) uniform Parameters
{
    layout(offset=0) mat4 world;
    layout(offset=64) mat4 viewProjection;
    layout(offset=128) bool animated;
    layout(offset=144) vec3 ambient;
    layout(offset=160) vec3 diffuse;
    layout(offset=176) vec3 specular;
    layout(offset=192) bool useExponent;
    layout(offset=208) vec3 eye;
    layout(offset=224) vec3 forward;
    layout(offset=240) int lightMode;
    layout(offset=256) bool showNormals;
    layout(offset=272) bool spots;
    layout(offset=288) vec4 points[2];
    layout(offset=320) vec4 attenuation[2];
};

struct Vertex
{
    vec4 position, normal, uv, weights;
    ivec4 joints;
};
layout(std430,binding=1) readonly buffer Mesh { Vertex vertices[]; };
layout(std430,binding=2) readonly buffer Bones { mat4 bones[]; };

layout(location=0) out vec2 uv;

layout(location=1) out vec3 normal;

layout(location=2) out vec3 worldPos;

void projectVertex()
{
    Vertex v = vertices[gl_VertexIndex];
    mat4 skin = mat4(1);
    if (animated && dot(v.weights, vec4(1)) > 0.00001)
    {
        skin = mat4(0);
        for (int i = 0; i < 4; ++i)
            if (v.weights[i] > 0.0)
                skin += bones[v.joints[i]] * v.weights[i];
    }
    vec4 position = world * skin * v.position;
    worldPos = position.xyz;
    mat3 rotation = mat3(skin);
    vec3 n = abs(determinant(rotation)) > 0.000001 ?
        transpose(inverse(rotation)) * v.normal.xyz : rotation * v.normal.xyz;
    if (dot(n, n) < 0.000001)
        n = v.normal.xyz;
    normal = normalize(transpose(inverse(mat3(world))) * n);
    uv = v.uv.xy;
    gl_Position = viewProjection * position;
}

void main()
{
    projectVertex();
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
}

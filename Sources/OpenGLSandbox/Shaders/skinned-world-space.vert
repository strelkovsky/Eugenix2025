#version 460 core

layout(location = 0) in vec3 Position;
layout(location = 1) in vec2 TexCoord;
layout(location = 2) in vec3 Normal;
layout (location = 3) in ivec4 BoneIDs;
layout (location = 4) in vec4 Weights;

uniform mat4 gWorld;
uniform mat4 gMVP;
uniform mat3 gNormalMatrix;

out vec2 TexCoord0;
out vec3 Normal0;
out vec3 FragPos0;
flat out ivec4 BoneIDs0; // модификатор flat указывает растеризатору не интерполировать, а просто копировать аттрибут без изменений.
out vec4 Weights0;

const int MAX_BONES = 100;
uniform mat4 gBones[MAX_BONES];

void main()
{
    mat4 BoneTransform = gBones[BoneIDs[0]] * Weights[0];
    BoneTransform     += gBones[BoneIDs[1]] * Weights[1];
    BoneTransform     += gBones[BoneIDs[2]] * Weights[2];
    BoneTransform     += gBones[BoneIDs[3]] * Weights[3];

    if (dot(Weights, vec4(1.0)) < 0.00001) BoneTransform = mat4(1.0);
    vec4 PosL = BoneTransform * vec4(Position, 1.0);

    vec4 worldPos = gWorld * PosL;
    
    FragPos0 = worldPos.xyz;
    TexCoord0 = TexCoord;
    // Linear blending can make the skin matrix singular at some poses.
    mat3 skin = mat3(BoneTransform);
    vec3 localNormal = abs(determinant(skin)) > 0.000001
        ? transpose(inverse(skin)) * Normal
        : skin * Normal;
    if (dot(localNormal, localNormal) < 0.000001) localNormal = Normal;
    Normal0 = normalize(gNormalMatrix * localNormal);

    BoneIDs0 = BoneIDs;
    Weights0 = Weights;

    gl_Position = gMVP * PosL;
}
#version 460
#include "Bistro.glsl"
#include "BistroWind.glsl"

#include "BistroGltfTransform.glsl"

layout(std430, binding = 2) readonly buffer TransformStream
{
    Transform transforms[];
};

#ifdef GLTF_MOTION
// The instance stream is sorted and compacted independently in each camera pass.
// Index the previous frame by scene node, never by gl_InstanceIndex.
layout(std430, binding = 3) readonly buffer PreviousTransforms { mat4 previousWorld[]; };
layout(location = 6) out vec4 previousClip;
layout(location = 7) out vec3 currentXYW;
layout(location = 8) flat out uint movingNode;
#endif

layout(location = 0) in vec3 position;
layout(location = 2) in vec2 coordinates;
layout(location = 3) flat out uint mirrored;
layout(location = 5) flat out int lodMask;
#ifdef GLTF_BINDLESS
layout(location = 4) flat out uint materialIndex;
#endif

#ifdef SHADOW_PASS
layout(location = 0) out vec2 uv;
#else
layout(location = 1) in vec3 normal;
layout(location = 0) out vec3 world;
layout(location = 1) out vec3 geometric;
layout(location = 2) out vec2 uv;
layout(location = 9) out vec4 groundFrame;
#endif

vec3 terrainNormal(float encoded)
{
    uvec3 rgb = (uvec3(uint(encoded)) >> uvec3(0, 8, 16)) & 255u;
    return (vec3(rgb) - 127.0) / 127.0;
}

void main()
{
    Transform t = transforms[gl_InstanceIndex];
    bool morph = t.bend.w == 0.0 && t.bend.z == 1.0;
    vec3 local = position;
    bool impostor = (t.materialIndex & 0x80000000u) != 0u;
    uint tile = (t.materialIndex >> 24) & 15u;
    vec3 facing = vec3(0);
    // A forest batch has one transform per patch. Each quad stores its
    // centre, two signed half extents and the original tree's yaw.
    bool forest = t.bend.w == 0.0 && t.bend.z == 2.0;
    vec2 corner = coordinates;
    int coverage = 0;
    if (forest)
    {
        vec2 extent = unpackHalf2x16(floatBitsToUint(coordinates.x));
        corner = step(vec2(0), extent);
        float c = cos(coordinates.y), s = sin(coordinates.y);
        mat3 rotation = mat3(vec3(c, 0, -s), vec3(0, 1, 0), vec3(s, 0, c));
        vec3 direction = eye - (t.world * vec4(position, 1)).xyz;
#if defined(SHADOW_PASS) && !defined(CAMERA_DEPTH)
        // Orthographic light direction. Shadow caches are independent of the camera.
        direction = -vec3(lightVP[0].z, lightVP[1].z, lightVP[2].z);
#else
        // At the nearest possible outer edge all trees have faded out.
        float fade = smoothstep(15.0, 19.9, length(direction.xz));
        int rank = int(round(64.0 * (1.0 - fade)));
        if (rank == 0)
            extent = vec2(0);
        else if (rank < 64)
            coverage = rank;
#endif
        vec3 scale = max(vec3(abs(extent.x), abs(extent.y), abs(extent.x)), vec3(.0001));
        tile = groveTile((transpose(rotation) * direction) / scale);
        mat3 basis = groveFrame(tile);
        local += rotation * (scale * (basis * vec3(sign(extent), 0)));
        facing = rotation * (basis[2] / scale);
    }
    else if (impostor)
    {
        mat3 basis = groveFrame(tile);
        local = vec3(0, position.z, 0) + basis * vec3(position.xy, 0);
        facing = basis[2];
    }
    vec3 heights = vec3(position.y, coordinates);
    // Every border vertex has identical stored heights. Pass its original Y
    // through bit for bit, even when adjacent chunks have unrelated phases.
    bool displace = morph && any(notEqual(heights, heights.xxx));
    if (displace)
        local.y = dot(heights, terrainWeights(t.bend.x));
    precise vec4 p = t.world * vec4(local, 1.0);
    // glTF uses unpacked positions. positionStep.xy carries the two submitted wind times.
    bool grass = t.bend.w < 0.0;
    bool bending = !morph && any(notEqual(t.bend.xy, vec2(0)));
    float height = clamp(((impostor ? local.y : position.y) - (grass ? 0.0 : t.bend.z)) * abs(t.bend.w), 0.0, 1.0);
#ifdef GLTF_MOTION
    precise vec4 rest = p;
#endif
    vec3 field = vec3(0);
    vec3 displacement = vec3(0);
    if (bending)
    {
        field = vec3(normalize(t.bend.xy), length(t.bend.xy));
        displacement = windDisplacement(p.xyz, vec4(field, positionStep.x), 1.0);
        p.xyz += displacement * (height * height);
    }
    lodMask = forest ? coverage : int(t.normalY.w);
    mirrored = t.normalX.w < 0.0 ? 1u : 0u;
#ifdef GLTF_BINDLESS
    materialIndex = impostor ? (t.materialIndex & 0x00ffffffu) : t.materialIndex;
#endif
    // Morph vertices repurpose UV for heights. The terrain spans [-2, 2] in XZ.
    uv = morph ? position.xz * .25 + .5 : coordinates;
    if (impostor || forest)
        uv = (corner + vec2(tile % 4u, tile / 4u)) * .25;
#if defined(SHADOW_PASS) && !defined(CAMERA_DEPTH)
    gl_Position = lightVP * p;
#else
#ifndef CAMERA_DEPTH
    world = p.xyz;
    vec3 n = impostor || forest ? facing : normal;
    if (morph)
        n = mat3(terrainNormal(normal.x), terrainNormal(normal.y), terrainNormal(normal.z)) *
            terrainWeights(t.bend.x);
    groundFrame = vec4(n, local.y);
    vec3 transformed = mat3(t.normalX.xyz, t.normalY.xyz, t.normalZ.xyz) * n;
    geometric = morph ? transformed : normalize(transformed);
    if (bending)
    {
        // Inverse transpose of the height-dependent bend, treating the local gust as constant.
        vec3 gradient = t.normalY.xyz * (2.0 * height * abs(t.bend.w));
        float scale = max(0.1, 1.0 + dot(gradient, displacement));
        geometric = normalize(geometric - gradient * (dot(geometric, displacement) / scale));
    }
#endif
    gl_Position = vp * p;
#ifdef GLTF_MOTION
    uint node = uint(abs(t.normalX.w)) - 1u;
    // Grass shares one previous * inverse(current) matrix per patch. Applying
    // it to the undeformed world point keeps each generated root stationary.
    mat4 previous = previousWorld[node];
    if (displace)
        local.y = dot(heights, terrainWeights(t.bend.y));
    if (grass)
        rest.xyz += t.world[1].xyz * t.bend.z;
    precise vec4 old = previous * (grass ? rest : vec4(local, 1.0));
    if (bending && old.w != 0.0)
        old.xyz += windDisplacement(old.xyz, vec4(field, positionStep.y), 1.0) * (height * height);
    // In the forward motion variant the inverseVP slot holds the previous VP.
    previousClip = inverseVP * old;
    currentXYW = gl_Position.xyw;
    bool moved = grass ? previous != mat4(1) : previous != t.world;
    moved = moved || (morph && t.bend.x != t.bend.y) || (grass && t.bend.z != 0.0);
    movingNode = moved || (bending && positionStep.x != positionStep.y) ? 1u : 0u;
#endif
    gl_Position.z = .5 * (gl_Position.z + gl_Position.w);
#endif
}

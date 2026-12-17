// A receiver stores positive view depth, octahedral shading normal and roughness.
// Zero depth marks the sky and surfaces which cannot receive a screen reflection.
layout(binding = 9) uniform sampler2D reflections;

vec4 receiverAt(ivec2 pixel, out vec4 world)
{
    vec2 uv = (vec2(pixel) + .5) / vec2(textureSize(depthMap, 0));
    float z = texelFetch(depthMap, pixel, 0).r;
    world = inverseVP * vec4(uv * 2.0 - 1.0, z, 1);
    float rough = texelFetch(baseRoughness, pixel, 0).a;
    if (z >= 1.0 || rough >= .54)
        return vec4(0);

    uvec4 b = uvec4(round(texelFetch(surfaceNormals, pixel, 0) * 255.0));
    vec2 oct = shadingOct(b);
    return vec4(1.0 / world.w, oct, rough);
}

float surfaceWeight(vec4 tap, float depth, vec3 normal, float rough)
{
    float dz = abs(tap.x - depth) / (.006 + .009 * depth);
    float dr = abs(tap.w - rough);
    if (tap.x <= 0.0 || dz >= 1.0 || dr >= .12)
        return 0.0;

    float cosine = dot(normal, octDecode(tap.yz));
    return (1.0 - dz * dz) * (1.0 - smoothstep(.025, .12, dr)) * smoothstep(.93, .997, cosine);
}

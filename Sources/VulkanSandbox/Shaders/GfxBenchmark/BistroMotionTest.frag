#version 460

// Optional, camera-relative rigid body for testing temporal reprojection.
// Overwrite both HDR and velocity only at the visible samples of a striped sphere.
layout(std140, binding = 0) uniform MotionTest
{
    vec4 current;  // View-space centre (positive Z forward) and radius.
    vec4 previous;
    vec4 lens;     // Focal length in pixels, near, far, history valid.
    vec4 jitter;
};
layout(binding = 5) uniform sampler2D depthMap;
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 motion;

void main()
{
    vec2 size = vec2(textureSize(depthMap, 0));
    vec2 offset = gl_FragCoord.xy - (.5 + jitter.xy) * size;
    vec3 ray = normalize(vec3(offset, lens.x));
    float t = dot(ray, current.xyz);
    float h = t * t - dot(current.xyz, current.xyz) + current.w * current.w;
    if (h <= 0.0)
        discard;
    vec3 hit = ray * (t - sqrt(h));
    float z = texelFetch(depthMap, ivec2(gl_FragCoord.xy), 0).r;
    if (hit.z * mix(1.0 / lens.y, 1.0 / lens.z, z) >= 1.0)
        discard;

    vec3 local = hit - current.xyz;
    vec3 normal = local / current.w;
    float stripe = step(0.0, sin(32.0 * (normal.x + .4 * normal.y)));
    vec3 albedo = mix(vec3(.015, .04, .09), vec3(1.8, .46, .025), stripe);
    float diffuse = max(dot(normal, normalize(vec3(-.5, .8, -.6))), 0.0);
    color = vec4(albedo * (.22 + .95 * diffuse), 1);

    // Reproject the same local point, excluding the current sampling offset.
    vec3 old = previous.xyz + local;
    // Mark dynamic coverage in the sign bit of current depth. The magnitude
    // remains comparable to the static layer without another render target.
    motion = vec4(0, 0, -hit.z, -1);
    vec2 oldOffset = lens.x * old.xy / old.z;
    if (lens.w != 0.0 && all(lessThan(abs(oldOffset), .5 * size)))
        motion = vec4(oldOffset - offset, -hit.z, old.z);
}

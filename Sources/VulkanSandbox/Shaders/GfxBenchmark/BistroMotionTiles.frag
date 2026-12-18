#version 460
#include "BistroShutter.glsl"

layout(binding = 5) uniform sampler2D motion;
layout(location = 0) out vec4 tile;

void main()
{
    // One maximum per 8x8 block. The last row/column absorbs any odd-size remainder.
    ivec2 size = textureSize(motion, 0);
    ivec2 start = ivec2(gl_FragCoord.xy) * 8;
    ivec2 stop = min(start + 8, size);
    stop = mix(stop, size, lessThan(size - stop, ivec2(8)));
    tile = vec4(0);
    for (int y = start.y; y < stop.y; ++y)
        for (int x = start.x; x < stop.x; ++x)
        {
            vec4 velocity = texelFetch(motion, ivec2(x, y), 0);
            vec2 v = halfTrail(velocity);
            float speed2 = dot(v, v);
            if (speed2 > tile.w)
                tile = vec4(v, velocity.z, speed2);
        }
}

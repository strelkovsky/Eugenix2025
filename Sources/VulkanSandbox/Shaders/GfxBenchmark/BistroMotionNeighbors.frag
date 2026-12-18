#version 460

layout(binding = 5) uniform sampler2D tiles;
layout(location = 0) out vec4 neighbor;

void main()
{
    // A 16 px half-trail can reach two adjacent 8 px tiles in either direction.
    // Test the footprint against each 4x4 destination to avoid spreading motion across a whole tile.
    ivec2 last = textureSize(tiles, 0) - 1;
    ivec2 dst = ivec2(gl_FragCoord.xy);
    ivec2 center = min(dst / 2, last);
    neighbor = texelFetch(tiles, center, 0);
    for (int y = max(center.y - 2, 0); y <= min(center.y + 2, last.y); ++y)
        for (int x = max(center.x - 2, 0); x <= min(center.x + 2, last.x); ++x)
        {
            ivec2 at = ivec2(x, y);
            vec4 tap = texelFetch(tiles, at, 0);
            vec2 delta = abs(vec2(at * 8 + 4 - dst * 4 - 2));
            if (tap.w > neighbor.w && all(lessThanEqual(delta, abs(tap.xy) + 6.5)))
                neighbor = tap;
        }
}

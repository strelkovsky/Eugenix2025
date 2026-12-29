#version 460

layout(std140, binding = 0) uniform DropletFrame
{
    vec4 lens; // Weather time, coverage, refraction, HDR input.
#ifdef GLTF_DROPLETS
    vec4 drainage; // Normalized age, amount, exit index, height in port radii.
    vec4 port;     // World up in camera space, tan(vertical FOV / 2).
#endif
};
layout(binding = 5) uniform sampler2D hdr;
#ifdef GLTF_DROPLETS
#include "BistroSceneRadiance.glsl"
#endif
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

vec3 random3(vec2 cell)
{
    vec3 p = fract(cell.xyx * vec3(.1031, .1030, .0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.xxy + p.yzz) * p.zyx);
}

// XY is the slope direction on the cap, Z its radius and W its soft footprint.
// Work in square pixels at 1080p, measured down from the top of the lens.
vec4 bead(vec2 delta, float radius, float stretch, float tilt)
{
    delta.y /= stretch;
    delta.x += delta.y * tilt;
    vec2 n = delta / max(.01, radius);
    n.x *= 1.0 - .13 * clamp(n.y, -1.0, 1.0);
    float edge = radius * (1.0 - length(n));
    float mask = smoothstep(-1.1, 1.1, edge) * smoothstep(.5, 2.0, radius);
    return vec4(n.x, n.y / stretch, radius, mask);
}

vec4 mergeDrops(vec4 a, vec4 b)
{
    return a.w * a.z > b.w * b.z ? a : b;
}

vec4 spray(vec2 p, float pitch, float time)
{
    vec2 cell = floor(p / pitch);
    vec3 seed = random3(cell);
    float cycle = time * (.10 + .17 * seed.z) + seed.x;
    vec3 shape = random3(cell + vec2(floor(cycle), 17.0));
    float age = fract(cycle);
    float growth = smoothstep(0.0, .045, age) * (1.0 - smoothstep(.63, 1.0, age));
    float radius = pitch * (.046 + .113 * shape.z * shape.z) * growth;
    vec2 center = .23 + .54 * shape.xy;
    vec4 drop = bead((fract(p / pitch) - center) * pitch, radius, .94 + .24 * seed.z, .3 * seed.x - .15);
    drop.w *= step(seed.y, lens.y);
    return drop;
}

vec4 rivulet(vec2 p, float time, out float wiped)
{
    // One winding track per column. Change tracks only once the tail is below the frame.
    float column = floor(p.x / 134.0);
    vec3 seed = random3(vec2(column, 29));
    float cycle = time * (.11 + seed.x * .16) + seed.y;
    vec3 shape = random3(vec2(column, floor(cycle) + 71.0));
    float activeTrack = step(shape.z, lens.y);
    float t = fract(cycle);
    float travel = t - .093 * (1.0 - exp(-10.0 * t));
    float head = -60.0 + 1580.0 * travel + 16.0 * sin(t * 38.0 + seed.z * 60.0);
    float y = head - p.y;
    float phase = p.y * .022 + 21.0 * shape.y;
    float x = p.x - (column * 134.0 + 40.0 + shape.x * 54.0)
              + 6.0 * sin(phase) + 1.8 * sin(phase * 2.6);
    float radius = 8.0 + shape.y * 8.5;
    float trail = smoothstep(0.0, 18.0, y) * (1.0 - smoothstep(32.0, 220.0, y)) * activeTrack;
    wiped = trail * (1.0 - smoothstep(.45, 1.4, abs(x) / radius));

    vec4 drop = bead(vec2(x, -y), radius, 1.24 + .18 * sin(phase), 0.0);
    drop.w *= activeTrack;
    // The thin film left behind breaks up into smaller beads.
    float width = radius * (.15 + .07 * sin(phase * 1.6));
    vec4 film = vec4(x / width, 0, width, .42 * trail * (1.0 - smoothstep(.2, 1.2, abs(x) / width)));
    float id = floor(p.y / 27.0);
    vec3 remnant = random3(vec2(column, id));
    vec2 offset = vec2(x + (remnant.x - .5) * 7.0, p.y - (id + .5) * 27.0);
    vec4 pearl = bead(offset, 1.0 + remnant.y * 3.2, 1.3, 0.0);
    pearl.w *= trail;
    return mergeDrops(drop, mergeDrops(film, pearl));
}

#ifdef GLTF_DROPLETS
// One finite event, with a different pattern per immersion. Unlike rain
// the beads never respawn. Small pinned beads outlast the mobile film.
vec4 pinnedDrops(vec2 p, float pitch)
{
    vec2 grid = p / pitch;
    vec3 seed = random3(floor(grid) + vec2(drainage.z, pitch));
    float lifetime = .48 + .52 * seed.x;
    float remaining = 1.0 - smoothstep(.16, lifetime, drainage.x);
    float radius = pitch * (.044 + .134 * seed.z * seed.z) * sqrt(remaining);
    vec2 center = .25 + .50 * seed.xy;
    center.y += .055 * drainage.x * seed.z;
    vec4 drop = bead((fract(grid) - center) * pitch, radius, 1.13, .16 * seed.y - .08);
    drop.w *= remaining * smoothstep(0.0, .18, drainage.y - .8 * seed.y);
    return drop;
}

vec4 drainTrack(vec2 p, out float swept)
{
    const float pitch = 116.0;
    float column = floor(p.x / pitch);
    vec3 seed = random3(vec2(column, drainage.z + 53.0));
    float t = max(0.0, drainage.x - .10 * seed.x);
    float head = 40.0 + 630.0 * seed.y + (1600.0 + 1900.0 * seed.z) * t * t;
    float phase = p.y * .017 + seed.z * 41.0;
    float x = p.x - (column + .28 + .44 * seed.x) * pitch
              + 6.0 * sin(phase) + 1.5 * sin(phase * 2.7);
    float y = head - p.y;
    float radius = 9.0 + 9.0 * seed.z;
    float width = radius * (.26 + .08 * sin(phase * 1.9));
    float strength = smoothstep(0.0, .2, drainage.y - .78 * seed.z);
    float trail = smoothstep(0.0, 20.0, y) * (1.0 - smoothstep(40.0, 320.0, y));
    trail *= smoothstep(0.0, 60.0, p.y - (40.0 + 630.0 * seed.y));
    swept = strength * smoothstep(0.0, 18.0, y) * (1.0 - smoothstep(.5, 1.6, abs(x) / radius)) *
            smoothstep(0.0, 24.0, p.y - (40.0 + 630.0 * seed.y));
    vec4 cap = bead(vec2(x, -y), radius, 1.28 + .55 * t, 0.0);
    vec4 film = vec4(x / width, 0, width, .56 * trail * (1.0 - smoothstep(.25, 1.1, abs(x) / width)));
    vec4 drop = mergeDrops(cap, film);
    drop.w *= strength;
    return drop;
}

// The sheet first clears at the top. Its receding edge refracts more
// strongly than the film, then breaks up into streaks and isolated beads.
vec4 exitWater(vec2 p)
{
    float t = drainage.x;
    float phase = .023 * p.x + 5.0 * drainage.z;
    float flow = phase + 1.8 * sin(.27 * phase + t * 9.0);
    float edge = -130.0 + 5550.0 * t + 42.0 * sin(flow) + 14.0 * sin(2.4 * phase);
    edge += 60.0 * sin(.34 * phase) * smoothstep(0.0, .13, t);
    float gap = p.y - edge;
    float sheet = smoothstep(-8.0, 12.0, gap) * (1.0 - smoothstep(.04, .26, t));
    float rim = 1.0 - smoothstep(0.0, 23.0, abs(gap));
    vec2 slope = .17 * vec2(sin(flow + .012 * gap), cos(.019 * gap + sin(phase)));
    slope += rim * vec2(.23 * cos(flow), .52);

    float swept;
    vec4 track = drainTrack(p, swept);
    vec4 beads = mergeDrops(pinnedDrops(p, 76.0), pinnedDrops(p + 29.0, 32.0));
    beads.w *= (1.0 - swept) * (1.0 - sheet);
    vec4 drop = mergeDrops(track, beads);
    drop = mergeDrops(drop, vec4(slope, 12.0, .42 * sheet + .41 * rim));
    drop.w *= sqrt(drainage.y) * smoothstep(0.0, .022, t) * (1.0 - smoothstep(.86, 1.0, t));
    return drop;
}
#endif

vec3 readLens(vec2 st, vec2 pixel)
{
    st = clamp(st, .5 * pixel, 1.0 - .5 * pixel);
    vec4 tap = textureLod(hdr, st, 0);
#ifdef GLTF_DROPLETS
    // The viewer may still have premultiplied scene coverage and a separate sky.
    if (tap.a < 1.0)
        return sceneRadiance(tap, st, vec2(st.x, 1.0 - st.y));
#endif
    return tap.rgb;
}

void main()
{
    vec2 size = vec2(textureSize(hdr, 0));
    vec2 p = vec2(uv.x, 1.0 - uv.y) * size * (1080.0 / size.y);
    color = texelFetch(hdr, ivec2(gl_FragCoord.xy), 0);
    vec4 drop = vec4(0);
    if (lens.y > 0.0)
    {
        float wiped;
        vec4 moving = rivulet(p, lens.x, wiped);
        vec4 still = mergeDrops(spray(p, 64.0, lens.x), spray(p + 83.0, 23.0, lens.x));
        still.w *= 1.0 - wiped;
        drop = mergeDrops(still, moving);
    }
#ifdef GLTF_DROPLETS
    if (drainage.x < 1.0)
        drop = mergeDrops(drop, exitWater(p));
    if (drainage.w < 1.0)
    {
        // Only expose the dry part of a half-submerged lens. Allow room
        // for the wave crests in lakePortDistance, even with TSR enabled.
        vec2 ndc = (uv * 2.0 - 1.0) * vec2(size.x / size.y, 1.0) * port.w;
        float up = dot(normalize(vec3(ndc, -1.0)), port.xyz);
        drop.w *= smoothstep(.11, .17, drainage.w + .82 * up);
    }
#endif
    if (drop.w <= 0.0)
        return;

    // Invert the background through the curved cap. Keep the rim slightly out of focus.
    vec2 n = drop.xy;
    float r2 = min(dot(n, n), 1.0);
    vec2 pixel = 1.0 / size;
    vec2 scale = vec2(1, -1) * pixel * (size.y / 1080.0);
    vec2 st = uv - scale * n * (11.0 + drop.z * 3.4) * lens.z;
    vec2 blur = scale * (1.1 + 1.8 * r2);
    vec3 glass = .25 * (readLens(st + blur, pixel) + readLens(st - blur, pixel)
                        + readLens(st + vec2(blur.x, -blur.y), pixel)
                        + readLens(st - vec2(blur.x, -blur.y), pixel));

    vec3 sky = readLens(uv - scale * vec2(n.x * 36.0, 95.0), pixel);
    vec2 light = n + vec2(.28, .54);
    float glint = exp2(-36.0 * dot(light, light));
    float crescent = smoothstep(.32, .85, n.y) * (1.0 - smoothstep(.64, 1.0, r2));
    glass *= 1.0 - .52 * smoothstep(.36, 1.0, r2);
    glass += (.04 * r2 + .55 * glint + .31 * crescent) * (min(sky, vec3(2)) + vec3(.16, .18, .21));
    if (lens.w == 0.0)
        glass = min(glass, vec3(1));
#ifdef GLTF_DROPLETS
    // Refracted samples already include the sky. Leave uncovered pixels for presentation.
    color = mix(color, vec4(glass, 1.0), drop.w * .87);
#else
    color.rgb = mix(color.rgb, glass, drop.w * .87);
#endif
}

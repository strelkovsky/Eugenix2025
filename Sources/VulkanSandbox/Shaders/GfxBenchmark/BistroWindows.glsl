// Two virtual planes behind the window. Project in street space so the
// interior stays in place while the camera or a reflection probe moves.
vec3 windowEmission(vec3 world, vec3 v, vec3 base)
{
    mat2 street = mat2(probeFrame.x, -probeFrame.y, probeFrame.y, probeFrame.x);
    vec2 p = street * world.xz;
    vec2 dir = street * v.xz;
    if (world.y > 5.0)
    {
        // Keep some upstairs rooms dark. Blinds follow the floor, not the UV seams.
        float level = floor((world.y - 7.0) / 5.0);
        float room = floor((p.x + p.y + 2.0) / 4.5);
        float warm = fract(room * .618 + level * .41);
        float blinds = .75 + .25 * cos(27.0 * world.y);
        return warm < .38 ? vec3(0) : vec3(.035, .016, .006) * blinds;
    }

    // Long shopfronts on either side of the corner entrance.
    bool front = p.x > .0;
    bool side = p.y < -3.0;
    vec2 axis = front ? vec2(1, 0) : side ? vec2(0, 1) : vec2(.7071);
    vec2 pos = vec2(dot(axis, p), world.y);
    float facing = abs(dot(vec2(-axis.y, axis.x), dir));
    vec2 slope = vec2(dot(axis, dir), v.y) / max(.22, facing);

    vec2 back = pos - 2.4 * slope;
    float bay = abs(mod(back.x + 1.5, 3.0) - 1.5);
    float row = mod(back.y, .62);
    float shelf = smoothstep(.035, .075, row) * (1.0 - smoothstep(.52, .61, row));
    float glow = exp(-1.3 * bay * bay);
    float panel = (.016 + .037 * glow) * (.42 + .58 * shelf);
    // Bottle silhouettes on the back shelves. Use smooth edges for distant probes.
    float slot = floor(back.x * 5.0);
    float height = .19 + .15 * fract(slot * .618 + floor(back.y / .62) * .37);
    float width = mix(.027, .068, smoothstep(.07, .13, height - row));
    float bottle = (1.0 - smoothstep(width, width + .03, abs(mod(back.x, .2) - .1))) *
                   (1.0 - smoothstep(height, height + .03, row));
    panel *= 1.0 - .70 * bottle * (1.0 - smoothstep(2.8, 3.1, back.y));
    panel *= 1.0 - .78 * smoothstep(1.34, 1.40, bay);
    panel *= smoothstep(1.1, 1.8, back.y) * (1.0 - smoothstep(4.0, 4.5, back.y));

    vec2 nearPane = pos - 1.1 * slope;
    vec2 lamp = vec2(abs(mod(nearPane.x + 1.5, 3.0) - 1.5), nearPane.y - 3.28);
    float shade = 1.0 - smoothstep(.10, .135, length(lamp * vec2(.55, 1.0)));
    float cord = (1.0 - smoothstep(.008, .025, lamp.x)) * step(.1, lamp.y);
    float halo = exp(-4.0 * dot(lamp, lamp));
    float light = .004 + panel * (1.0 - .85 * cord) + .05 * halo + .28 * shade;
    float counter = smoothstep(1.53, 1.60, nearPane.y);
    light *= mix(.13, 1.0, counter) * smoothstep(.02, .45, facing);

    // G-buffer emission is decoded and multiplied by six in the lighting pass.
    return vec3(1.0, .45, .16) * light * (.86 + base.g) + vec3(.65, .52, .30) * (.09 * shade);
}

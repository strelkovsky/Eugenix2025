// The last 1024 rows of the shared depth atlas contain an orthographic
// projection along the rain vector. The viewport is square, with a 64 m span.
float rainExposure(sampler2D atlas, vec3 point)
{
    vec3 clip = (rainVP * vec4(point, 1)).xyz;
    if (max(abs(clip.x), abs(clip.y)) >= 1.0)
        return 0.0;
    int side = int(weather.w);
    ivec2 at = ivec2((.5 * clip.xy + .5) * float(side));
    at.y += textureSize(atlas, 0).y - side;
    return step(clip.z - .0015, texelFetch(atlas, at, 0).r);
}

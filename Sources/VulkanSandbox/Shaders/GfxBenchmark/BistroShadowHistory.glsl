// RGBA16F stores visibility, positive view depth, two six-bit octahedral coordinates
// and a sample count. Integers up to 16 * 64 + 62 are exact in binary16.
vec4 packShadow(float mean, float depth, vec2 oct, float count)
{
    return vec4(mean, depth, oct.x + 64.0 * count, oct.y);
}

float sampleCount(vec4 history)
{
    return floor(history.z / 64.0);
}

vec3 receiverNormal(vec4 history)
{
    return octDecode(vec2(history.z - 64.0 * sampleCount(history), history.w) / 62.0);
}

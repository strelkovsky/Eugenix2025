// Convert local errors to world units with an upper bound on the largest singular
// value. This covers mirrored, non-uniform and sheared parent transforms.
uint selectLevel(Batch batch, mat3 m, float limit, uint previous, float band)
{
    if (limit <= 0.0)
        return 0;

    mat3 gram = transpose(m) * m;
    vec3 sums = abs(gram[0]) + abs(gram[1]) + abs(gram[2]);
    float scale = sqrt(max(max(sums.x, sums.y), sums.z));
    // Keep an existing coarse level longer than it takes to enter it.
    float limit2 = limit * (previous >= 2 ? 1.0 + band : 1.0 - band);
    float limit1 = limit * (previous >= 1 ? 1.0 + band : 1.0 - band);
    if (batch.lodIndices.w != 0 && batch.lodErrors.y * scale <= limit2)
        return 2;
    return batch.lodErrors.x * scale <= limit1 ? 1 : 0;
}

uint selectLod(Batch batch, Transform t, uint previous, float band)
{
    if (batch.lodIndices.y == 0)
        return 0;

    // A detailed page never retires closer than four units. Finish the
    // usual complementary mesh/atlas fade before handing trees to a patch.
    if (forestTree != 0u && batch.materialIndex + 1u == forestTree && batch.lodErrors.w < 0.0 &&
        distance(eyeLod.xz, t.world[3].xz) >= (previous == 2u ? 3.2 : 3.6))
        return 2u;
    mat3 m = mat3(t.world);
    vec3 extents = mat3(abs(m[0]), abs(m[1]), abs(m[2])) * (batch.extents + windPadding(t));
    vec3 delta = abs(eyeLod.xyz - (t.world * batch.center).xyz) - extents;
    float distanceToBox = length(max(delta, vec3(0)));
    uint level = selectLevel(batch, m, distanceToBox * eyeLod.w, previous, band);
    if (batch.lodErrors.w >= 0.0 || level == 0u)
        return level;

    // The camera reuses slot 2. Shadow selection still uses the original
    // mesh errors. Use the same hysteresis as the transition history.
    vec3 span = 2.0 * batch.extents * vec3(length(m[0]), length(m[1]), length(m[2]));
    float limit = distanceToBox * impostorRatio * (previous == 2u ? 1.0 + band : 1.0 - band);
    return max(max(span.x, span.y), span.z) <= limit ? 2u : 1u;
}

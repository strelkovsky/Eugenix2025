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

    mat3 m = mat3(t.world);
    vec3 extents = mat3(abs(m[0]), abs(m[1]), abs(m[2])) * (batch.extents + windPadding(t));
    vec3 delta = abs(eyeLod.xyz - (t.world * batch.center).xyz) - extents;
    float limit = length(max(delta, vec3(0))) * eyeLod.w;
    return selectLevel(batch, m, limit, previous, band);
}

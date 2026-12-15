// Mip 0 occupies the left side. Stack smaller ceil-sized levels on the right,
// reserving one extra row per level for rounding when the height is odd.
ivec2 levelOrigin(ivec2 base, int level)
{
    if (level == 0)
        return ivec2(0);
    return ivec2(base.x, base.y - (base.y >> (level - 1)) + level - 1);
}

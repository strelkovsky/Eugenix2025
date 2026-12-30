// Included by SceneRenderer. The LUT is independent of the scene and viewport.
static bool supportsGrading(const RasterLesson& app)
{
    constexpr auto size = Bistro::ColorGrading::size;
    VkImageFormatProperties image{};
    VkFormatProperties format{};
    vkGetPhysicalDeviceFormatProperties(app._vk.physicalDevice, hdr, &format);
    return (format.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) &&
           vkGetPhysicalDeviceImageFormatProperties(app._vk.physicalDevice, hdr, VK_IMAGE_TYPE_3D,
                                                    VK_IMAGE_TILING_OPTIMAL, Texture::volumeUsage, 0,
                                                    &image) == VK_SUCCESS &&
           image.maxExtent.width >= size && image.maxExtent.height >= size && image.maxExtent.depth >= size &&
           graphicsCompute(app);
}

static Result<Texture*> createGradeLut(RasterLesson& app)
{
    constexpr auto size = Bistro::ColorGrading::size;
    return app.persistentVolume({size, size, size}, hdr);
}

static Status bakeGrading(RasterLesson& app, Bistro::ColorGrading& grade, Texture* lut)
{
    const auto& look = grade.look;
    Push values;
    values.color = vec4(look.temperature, look.tint, look.contrast, look.saturation);
    values.params = vec4(look.split, look.lift, 0, 0);
    constexpr auto groups = (Bistro::ColorGrading::size + 3) / 4;
    lut->transition(app.cmd, VK_IMAGE_LAYOUT_GENERAL);
    EX_TRY(app.dispatch("BistroGrade.comp", {.output = lut, .sync = ComputeSync::ImageTransition},
                        values, groups, groups, groups));
    app.sample(lut);
    ++grade.builds;
    grade.dirty = false;
    return {};
}

// The six 2D slots can all be occupied by HDR, TAA, clouds and bloom.
// Binding 13 is a fixed four-element table. Only its first entry is sampled.
static Status prepareGrading(RasterLesson& app, Bistro::ColorGrading& grade, Texture*& lut, DisplayInputs& display)
{
    if (!lut)
        EX_ASSIGN(lut, createGradeLut(app));
    if (grade.dirty)
    {
        EX_TRY(bakeGrading(app, grade, lut));
        std::printf("glTF grade %s | LUT builds %u | intensity %.2f\n", grade.name(), grade.builds, grade.strength);
    }
    display.gradeLut = lut;
    return {};
}

#include "Tutorials/PassBindings.h"
#include <cstdio>

using namespace Eugenix::Vulkan;
using namespace Eugenix::Vulkan::Tutorial;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Pass binding check failed at line %d: %s\n", __LINE__, #expression); \
            return 1; \
        } \
    } while (false)

int main()
{
    Texture images[16];
    Buffer materials;
    Inputs lighting{.cube = &images[6], .localDepth = &images[12], .groundMaps = {&images[13], &images[14]}};
    lighting.bindEnvironment(&images[5], &images[8], &images[9], &images[10], &images[11]);

    auto camera = lighting;
    camera.bindSurfaceTable(&materials, &images[4]);
    CHECK(camera.vertices == &materials && !lighting.vertices && !lighting.image(4));
    for (unsigned i = 4; i < 15; ++i)
        CHECK(camera.image(i) == (i == 7 ? nullptr : &images[i]));

    Inputs shadow;
    shadow.bindCaster(&images[0], true);
    CHECK(shadow.materialMask == 1 && shadow.image(0) == images);
    for (unsigned i = 1; i < 15; ++i)
        CHECK(!shadow.image(i));
    shadow.bindCaster(&images[1]);
    CHECK(!shadow.materialMask && shadow.image(0) == &images[1]);

    DisplayInputs display{.color = images};
    CHECK(display.shader() == "BistroScenePresent.frag");
    display = {.color = images, .taaDepth = images + 1, .clouds = images + 2, .sky = images + 6,
               .exposure = &materials, .bloom = images + 3, .bloomDetail = images + 4,
               .lens = images + 5, .gradeLut = images + 8};
    CHECK(display.shader() == "BistroSceneIBLTAAAutoGlowGraded.frag");
    const auto full = display.inputs();
    for (unsigned i = 0; i <= 6; ++i)
        CHECK(full.image(i) == &images[i]);
    for (auto* image : full.table)
        CHECK(image == images + 8);
    CHECK(full.instances == &materials && full.storageAccess[1] == DrawTrace::Access::Input);
    display.resolveSky(images + 9);
    CHECK(display.shader() == "BistroScenePresentTAAAutoGlowGraded.frag");
    CHECK(display.color == images + 9 && !display.inputs().image(2) && !display.inputs().cube);
    CHECK(full.cube == images + 6 && full.image(2) == images + 2);

    ReflectionHistory history{.response = images, .normals = images + 1, .receiver = images + 2,
                              .depth = images + 3, .trace = images + 4, .previous = images + 5,
                              .motion = images + 6, .output = images + 7};
    auto temporal = history.inputs();
    for (unsigned i = 0; i < 8; ++i)
        CHECK(temporal.image(i) == &images[i]);
    CHECK(temporal.sync == ComputeSync::ImageTransition);
    history.motion = nullptr;
    CHECK(!history.inputs().cube && temporal.cube == &images[6]);

    temporal.output->levels = 4;
    temporal.outputLevel = 2;
    temporal.inputMip = 1;
    CHECK(temporal.mip(0) == 1 && temporal.mip(7) == 2);
    CHECK(temporal.mip(1) == VK_REMAINING_MIP_LEVELS);
    CHECK(camera.mip(0) == VK_REMAINING_MIP_LEVELS && camera.sync == ComputeSync::Global);
    CHECK(!camera.mesh && camera.storageRanges.empty() && !camera.constants.descriptor.buffer);
    return 0;
}

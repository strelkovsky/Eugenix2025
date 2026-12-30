#include "../RegisterSample.h"
#include "../../1-ClearArea.h"
#include "../../2.0-Triangle.h"
#include "../../2.1-TriangleDynamicRendering.h"
#include "../../2.2-TriangleRendererDrafts.h"
#include "../../3.0-UBO.h"
#include "../../4.0-Texture.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using Browser::Topic;

    Entries Basics()
    {
        static constexpr TestEntry entries[] = {
            sample<ClearAreaApp>("1", "Clear",
                Browser::Basics, Topic::Basics, "Clear color"),
            sample<TriangleApp>("2", "Triangle",
                Browser::Basics, Topic::Basics, "Triangle"),
            sample<TriangleDynRenderApp>("3", "Dynamic rendering",
                Browser::Basics, Topic::Basics, "Dynamic rendering"),
            sample<UBOApp>("4", "UBO",
                Browser::Basics, Topic::Basics, "Uniform buffer (UBO)"),
            sample<TexturedApp>("5", "Texture",
                Browser::Basics, Topic::Materials, "Texture sampling"),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups

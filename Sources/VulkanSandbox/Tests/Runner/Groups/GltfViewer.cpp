#include "../RegisterSample.h"
#include "../../GltfViewerApp.h"

namespace Eugenix::Vulkan::Runner::Groups
{
    using namespace Tutorial;
    using Browser::Topic;

    static std::shared_ptr<VulkanSampleApp> createViewer(const char* title, int frames, const SampleOptions& options)
    {
        if (options.viewer)
            return std::make_shared<GltfViewerApp>(title, frames, *options.viewer);
        return std::make_shared<GltfViewerApp>(title, frames);
    }

    Entries GltfViewer()
    {
        static constexpr TestEntry entries[] = {
            sample<GltfViewerApp, createViewer>("84", "Scene Renderer - glTF Viewer",
                Browser::Tools, Topic::Scenes, "glTF Viewer"),
        };
        return entries;
    }
} // namespace Eugenix::Vulkan::Runner::Groups

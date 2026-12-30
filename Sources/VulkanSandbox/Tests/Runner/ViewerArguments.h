#pragma once

#include "SampleOptions.h"
#include <string_view>

namespace Eugenix::Vulkan::Runner
{
    enum class Argument { Unhandled, Accepted, Invalid };

    std::shared_ptr<Tutorial::GltfViewerOptions> makeViewerOptions();
    Argument viewerFlag(Tutorial::GltfViewerOptions& viewer, std::string_view id, std::string_view key);
    Argument viewerValue(SampleOptions& options, std::string_view id, std::string_view key, std::string_view value);
    bool validateViewer(Tutorial::GltfViewerOptions& viewer);
} // namespace Eugenix::Vulkan::Runner

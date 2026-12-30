#pragma once

#include <memory>

namespace Eugenix::Vulkan
{
    namespace Tutorial
    {
        struct GltfViewerOptions;
    }

    struct SampleOptions
    {
        std::shared_ptr<Tutorial::GltfViewerOptions> viewer;
        float gameShadows = 1.f;
    };
} // namespace Eugenix::Vulkan

#pragma once

#include "Registry.h"
#include "SampleOptions.h"
#include <type_traits>

namespace Eugenix::Vulkan
{
    namespace Tutorial
    {
        class SampleApp;
    }

    namespace Runner
    {
        template <class App>
        std::shared_ptr<VulkanSampleApp> createSample(const char* title, int frames, const SampleOptions&)
        {
            if constexpr (std::is_base_of_v<Tutorial::SampleApp, App>)
                return std::make_shared<App>(title, frames);
            else
            {
                auto app = std::make_shared<App>();
                app->setFrameLimit(frames);
                return app;
            }
        }

        template <class App, decltype(TestEntry::make) Factory = createSample<App>>
        constexpr TestEntry sample(std::string_view key, const char* title, Browser::Collection group,
                                   Browser::Topic topic, const char* label,
                                   Browser::Workgroup first = {}, Browser::Workgroup second = {})
        {
            return {key, title, Factory, std::is_base_of_v<Tutorial::SampleApp, App>,
                    group, topic, label, {first, second}};
        }
    }
} // namespace Eugenix::Vulkan

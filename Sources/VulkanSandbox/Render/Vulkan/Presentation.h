#pragma once

#include "Swapchain.h"

namespace Eugenix
{
    class Window;
}

namespace Eugenix::Vulkan
{
    class Presentation
    {
      public:
        struct Client
        {
            virtual Status attachPresentation(bool formatChanged) = 0;
            virtual void detachPresentation() = 0;

          protected:
            ~Client() = default;
        };

        // Device and window outlive the session. Attach only after preparing the sample.
        Status initialize(const VulkanDeviceInfo& vk, Window& window, bool automated);
        Status attach(Client& client);
        Status requestRebuild();
        // False skips the update and draw on a rebuild or close.
        Result<bool> prepare();
        const Swapchain& swapchain() const { return _swapchain; }

        // Shutdown follows the application's final queue drain.
        void detach();
        void shutdown();

      private:
        Status replace();
        Status connect(bool formatChanged);

        Swapchain _swapchain;
        const VulkanDeviceInfo* _vk{};
        Window* _window{};
        Client* _client{};
        bool _automated{};
        bool _pending{};
    };
} // namespace Eugenix::Vulkan

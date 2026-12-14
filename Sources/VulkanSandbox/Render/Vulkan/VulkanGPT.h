#pragma once

#include "Vulkan.h"

namespace gpt_research
{
    // TODO see For current Vulkan Work in Obsidian

    class IRenderer
    {
    public:
        virtual void RenderFrame() = 0;

        virtual void WaitIdle() = 0;
    };

    class VulkanRenderer final : public IRenderer
    {
        // ...
    };

    class OpenGLRenderer final : public IRenderer
    {
        // ...
    };

    //
}

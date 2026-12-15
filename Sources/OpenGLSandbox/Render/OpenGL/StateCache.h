#pragma once

#include "Engine/Render/BindingCache.h"

namespace Eugenix::Render::OpenGL
{
    // Opt in per frame. Invalidate after external program/VAO changes within the pass.
    struct StateCache
    {
        BindingStats stats;
        BindingCache<uint32_t> program, vao;

        void BeginFrame()
        {
            stats = {.enabled = stats.enabled};
            Invalidate();
        }

        void Invalidate()
        {
            program = {};
            vao = {};
        }
    };
} // namespace Eugenix::Render::OpenGL

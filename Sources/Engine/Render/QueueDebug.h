#pragma once

#include "Engine/Debug/DebugDraw.h"

namespace Eugenix::Render
{
    // One inspector per camera. Freeze only the visibility test, never the display camera.
    struct QueueDebug
    {
        bool enabled{};
        bool boxes = true;
        bool spheres = true;
        bool frustum = true;
        bool freeze{};
        bool fourViews{};
        Debug::DrawList lines;
        glm::mat4 display{1};
        float nearClip{};

        const glm::mat4& Begin(const glm::mat4& viewProjection, float nearDepth)
        {
            lines.Clear();
            lines.SetDepth(Debug::DrawList::Depth::Overlay);
            fourViews = false;
            display = viewProjection;
            if (!freeze || !captured || nearClip != nearDepth)
                volume = viewProjection;
            nearClip = nearDepth;
            captured = freeze;
            if (frustum)
                lines.Frustum(volume, Debug::Color::Yellow, nearClip);
            return volume;
        }

        void Record(const glm::mat4& model, const Math::BoundingBox& box, bool visible)
        {
            if (boxes)
                lines.Bounds(model, box, visible ? Debug::Color::Green : Debug::Color::Red);
        }

        void Record(const glm::mat4& model, const Math::BoundingSphere& sphere, bool visible)
        {
            if (spheres)
                lines.Bounds(model, sphere, visible ? Debug::Color::Green : Debug::Color::Red);
        }

        void Close()
        {
            enabled = freeze = captured = false;
            lines.Clear();
        }

      private:
        bool captured{};
        glm::mat4 volume{1};
    };
} // namespace Eugenix::Render

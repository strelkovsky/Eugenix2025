#pragma once

#include <array>

#include "SceneDrawing.h"

namespace Eugenix::Tutorial
{
    inline auto MakeSSAORoom(Mesh& mesh, float angle)
    {
        return std::array{
            MakeObject(mesh, { 0.0f, -1.15f, 0.0f }, { 5.0f, 0.15f, 5.0f }, { 0.64f, 0.67f, 0.70f }),
            MakeObject(mesh, { 0.0f, 1.2f, -4.8f }, { 5.0f, 2.2f, 0.15f }, { 0.48f, 0.53f, 0.61f }),
            MakeObject(mesh, { -4.8f, 1.2f, 0.0f }, { 0.15f, 2.2f, 5.0f }, { 0.46f, 0.52f, 0.58f }),
            MakeObject(mesh, { -1.3f, -0.25f, -1.0f }, { 0.7f, 0.75f, 0.7f }, { 0.85f, 0.43f, 0.17f }, angle),
            MakeObject(mesh, { 1.2f, -0.45f, 0.2f }, { 0.55f, 0.55f, 0.55f }, { 0.20f, 0.53f, 0.82f }, 0.3f),
            MakeObject(mesh, { 0.0f, -0.7f, 1.8f }, { 0.3f, 0.3f, 0.3f }, { 0.40f, 0.75f, 0.30f }, 0.2f)
        };
    }
}

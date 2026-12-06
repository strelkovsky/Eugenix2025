#pragma once

#include "SceneDrawing.h"

namespace Eugenix::Tutorial
{
    inline Scene MakePointShadowRoom(Mesh& mesh)
    {
        return {
            MakeObject(mesh, { 0, -1.15f, 0 }, { 5, 0.15f, 5 }, { 0.56f, 0.61f, 0.66f }),
            MakeObject(mesh, { 0, 1.2f, -4.8f }, { 5, 2.2f, 0.15f }, { 0.48f, 0.55f, 0.63f }),
            MakeObject(mesh, { -1.9f, -0.15f, -1.1f }, { 0.6f, 0.85f, 0.6f }, { 0.84f, 0.35f, 0.12f }, 0.3f),
            MakeObject(mesh, { 1.8f, -0.35f, -1.3f }, { 0.6f, 0.65f, 0.6f }, { 0.15f, 0.48f, 0.8f }, -0.2f),
            MakeObject(mesh, { 0.0f, -0.55f, 2.3f }, { 0.45f, 0.45f, 0.45f }, { 0.35f, 0.72f, 0.25f }, 0.4f)
        };
    }
}

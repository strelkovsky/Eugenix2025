#pragma once

#include "Mesh.h"
#include "Scene.h"

namespace Eugenix::Tutorial
{
    // The pass binds its program and target. The callback sets per-object uniforms.
    template <typename Objects, typename SetObjectUniforms>
    void DrawScene(const Objects& scene, SetObjectUniforms setObjectUniforms)
    {
        Mesh* boundMesh = nullptr;
        for (const auto& object : scene)
        {
            Mesh& mesh = object.mesh.get();
            if (boundMesh != &mesh)
            {
                mesh.Bind();
                boundMesh = &mesh;
            }
            setObjectUniforms(object);
            mesh.DrawBound();
        }
    }
}

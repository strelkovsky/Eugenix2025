#pragma once

#include "Mesh.h"
#include "Scene.h"

namespace Eugenix::Tutorial
{
    // The pass binds its program and target. The callback sets per-object uniforms.
    template <typename SetObjectUniforms>
    void DrawScene(const Scene& scene, SetObjectUniforms setObjectUniforms)
    {
        Mesh* boundMesh = nullptr;
        for (const SceneObject& object : scene)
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

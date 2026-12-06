#pragma once

#include <functional>
#include <vector>

#include <glm/glm.hpp>

namespace Eugenix::Tutorial
{
    class Mesh;

    struct SceneObject
    {
        // The application owns the mesh for the lifetime of the scene.
        std::reference_wrapper<Mesh> mesh;
        glm::mat4 model{ 1.0f };
        glm::vec3 color{ 1.0f };
        bool emissive{};
    };

    using Scene = std::vector<SceneObject>;
}

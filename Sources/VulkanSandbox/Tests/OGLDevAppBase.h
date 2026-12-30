#pragma once
#include "Tutorials/PhongScene.h"
namespace Eugenix::Vulkan::Tutorial
{
    class OGLDevAppBase final : public PhongScene
    {
      public:
        OGLDevAppBase(const char* title, int frames) : PhongScene(title, frames, vec3(0, 4, 10), false) {}

      private:
        Actor _mesh, _mesh2;
        Status prepareSample() override
        {
            EX_TRY(load(_mesh, "box_terrain/box_terrain.obj"));
            EX_TRY(load(_mesh2, "Vanguard.dae"));
            return {};
        }
        Status drawSample() override
        {
            EX_TRY(startScene());
            EX_TRY(renderMesh(_mesh, {0.0f, -0.5f, 0.0f}, {}, 1.0f));
            EX_TRY(renderMesh(_mesh2, {0.0f, 0.0f, 0.0f}, {glm::radians(-90.0f), 0.0f, 0.0f}, 1.0f));
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial

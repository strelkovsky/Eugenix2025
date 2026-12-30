#pragma once
#include "LearnOpenGLApp-Base.h"
#include "SandboxCommon/Scenes/ColorBlending.h"

namespace Eugenix::Vulkan::Tutorial
{
    class LearnOpenGLColorBlendingApp final : public LearnOpenGLAppBase
    {
      public:
        LearnOpenGLColorBlendingApp(const char* title, int frames)
            : LearnOpenGLAppBase(title, LearnBlending, frames)
        {
        }

      private:
        Status prepareSample() override
        {
            EX_TRY(prepareScene());
            EX_ASSIGN(windowMap,
                      loadMap(fs::path(SANDBOX_ASSETS) / "Textures/blending_transparent_window.png", true));
            return {};
        }

        Status drawSample() override
        {
            namespace Scene = Sandbox::Scenes::Blending;

            EX_TRY(updateLights());
            Scene::BuildQueue(_queue, vec3(scene.eye), elapsed, lights,
                              {scene.vp, Math::Frustum::NearZO,
                               _stats.queue.frustumCulling, &_queueDebug},
                              suitBounds);
            const auto order = enabled ? Render::TransparentOrder::BackToFront
                                       : Render::TransparentOrder::Submission;

            Program lit{"mesh.vert", "lights.frag"};
            lit.wire = wireframe;
            Program alpha{"mesh.vert", "lights.frag"};
            alpha.blend = Blend::Alpha;
            alpha.depthWrite = false;

            EX_TRY(begin({color}, depth));
            for (const auto batch : _queue.Batches(_stats.queue, order))
            {
                switch (batch.front().material)
                {
                case Scene::Container:
                    for (const auto& item : batch)
                        EX_TRY(object(cube, item.model, item.color, 0, lit,
                                      {.instances = lightBuffer, .textures = {container, specular}}));
                    break;
                case Scene::Suit:
                    for (const auto& item : batch)
                        EX_TRY(drawSuit(item.model, lit));
                    break;
                case Scene::Metal:
                    for (const auto& item : batch)
                        EX_TRY(object(floorMesh, item.model, item.color, 1, lit,
                                      {.instances = lightBuffer, .textures = {floorMap, specular}}));
                    break;
                case Scene::Lamp:
                    for (const auto& item : batch)
                        EX_TRY(object(cube, item.model, item.color, 2));
                    break;
                case Scene::Window:
                    for (const auto& item : batch)
                        EX_TRY(object(plane, item.model, item.color, 0, alpha,
                                      {.instances = lightBuffer, .textures = {windowMap, specular}}));
                    break;
                }
            }
            end();
            return {};
        }

        Status drawGui() override
        {
            editLights();
            return {};
        }

        void sceneControls() override
        {
            toggle("Sort transparent panes");
        }

        Render::RenderQueue _queue;
        Texture* windowMap{};
    };
} // namespace Eugenix::Vulkan::Tutorial

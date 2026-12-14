#include "Engine/Render/RenderQueue.h"
#include "SandboxCommon/Scenes/ColorBlending.h"

#include <array>
#include <cstdio>
#include <limits>

namespace
{
    using namespace Eugenix;
    using namespace Eugenix::Render;
    namespace Blending = Sandbox::Scenes::Blending;

    int failures{};

    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    RenderItem item(int id, RenderLayer layer, uint32_t pipeline, uint32_t material, uint32_t mesh, float x)
    {
        return {layer,
                pipeline,
                material,
                mesh,
                glm::translate(glm::mat4(1), glm::vec3(x, 0, 0)),
                glm::vec4(float(id), 0, 0, 1)};
    }

    template <std::size_t N>
    void expect(RenderQueue& queue, const std::array<int, N>& ids, const char* message,
                TransparentOrder order = TransparentOrder::BackToFront)
    {
        std::size_t i = 0;
        for (const auto& entry : queue.Sorted(order))
        {
            check(i < ids.size() && entry.color.x == ids[i], message);
            ++i;
        }
        check(i == ids.size(), "Every submitted item must survive sorting");
    }

    void checkOrdering()
    {
        constexpr auto opaque = RenderLayer::Opaque;
        constexpr auto alpha = RenderLayer::Transparent;
        RenderQueue queue;
        queue.Begin({1, 0, 0});
        check(queue.Sorted().empty(), "Empty queue");

        queue.Submit(item(0, alpha, 0, 0, 0, 2));
        queue.Submit(item(1, opaque, 2, 0, 0, 1));
        queue.Submit(item(2, opaque, 1, 1, 0, 1));
        queue.Submit(item(3, alpha, 9, 8, 7, 5));
        queue.Submit(item(4, opaque, 1, 0, 1, 1));
        queue.Submit(item(5, opaque, 1, 0, 0, 5));
        queue.Submit(item(6, opaque, 1, 0, 0, 3));
        queue.Submit(item(7, alpha, 0, 0, 0, -3));
        queue.Submit(item(8, opaque, 1, 0, 0, -1));

        const std::array sorted{6, 8, 5, 4, 2, 1, 3, 7, 0};
        expect(queue, sorted, "Opaque state groups, front to back, then transparent back to front");
        expect(queue, std::array{6, 8, 5, 4, 2, 1, 0, 3, 7}, "Restore transparent submission order",
               TransparentOrder::Submission);
        expect(queue, sorted, "Sorting again preserves ties");

        queue.Begin({0, 0, 0});
        queue.Submit(item(1, alpha, 1, 2, 3, 10), {0, 0, 1});
        queue.Submit(item(2, alpha, 1, 2, 3, 2));
        queue.Submit(item(3, alpha, 1, 2, 3, 0), {std::numeric_limits<float>::quiet_NaN(), 0, 0});
        expect(queue, std::array{2, 1, 3}, "Reset, explicit sort origin and non-finite fallback");
        queue.Begin({0, 0, 5});
        queue.Submit(item(1, alpha, 1, 2, 3, 10), {0, 0, 1});
        queue.Submit(item(2, alpha, 1, 2, 3, 2), {0, 0, 2});
        expect(queue, std::array{1, 2}, "Camera position is refreshed each frame");
    }

    void checkScene()
    {
        std::array<Sandbox::Light, 3> lights{};
        lights[0].type = Sandbox::LightType::Directional;
        lights[1].type = Sandbox::LightType::Point;
        lights[1].position = {2, 1, 3};
        lights[1].diffuse = {0.5f, 0.25f, 1};
        lights[2].type = Sandbox::LightType::Spot;

        RenderQueue queue;
        Blending::BuildQueue(queue, {0, 0, 4}, 0.5f, lights);
        const auto sorted = queue.Sorted();
        check(sorted.size() == 18, "Ten cubes, a suit, a floor, one point light and five windows");
        if (sorted.size() != 18)
            return;
        check(sorted[10].mesh == Blending::Nanosuit && sorted[11].mesh == Blending::Floor,
              "Opaque model and floor");
        check(sorted[12].pipeline == Blending::Unlit && sorted[12].color == glm::vec4(lights[1].diffuse, 1),
              "Lamp color and pipeline");
        constexpr std::array<std::size_t, 5> order{3, 0, 4, 1, 2};
        for (std::size_t i = 0; i < order.size(); ++i)
        {
            const auto& pane = sorted[13 + i];
            check(pane.layer == RenderLayer::Transparent && pane.mesh == Blending::Pane,
                  "All windows follow opaque geometry");
            const auto left = glm::vec3(pane.model * glm::vec4(-1, 0, 0, 1));
            check(glm::distance(left, Blending::windows[order[i]]) < 1e-5f, "Window transform and order");
        }

        const auto original = queue.Sorted(TransparentOrder::Submission);
        for (std::size_t i = 0; i < Blending::windows.size(); ++i)
            check(original[13 + i].model[3].z == Blending::windows[i].z, "Sort toggle");

        Blending::BuildQueue(queue, {0, 0, -4}, 0.5f, {});
        const auto reversed = queue.Sorted();
        check(reversed.size() == 17 && reversed.back().model[3].z == -2.3f,
              "Camera behind panes and no marker lights");
    }
} // namespace

int main()
{
    checkOrdering();
    checkScene();
    return failures == 0 ? 0 : 1;
}

#pragma once

#include <algorithm>
#include <cstdint>
#include <glm/glm.hpp>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    struct Weather
    {
        static constexpr const char* modes[] = {"off", "rain", "wet"};
        static constexpr uint32_t tile = 1024;
        static constexpr uint32_t drops = 42000;
        static constexpr const char* cloudModes[] = {"off", "scattered", "overcast"};
        int mode{}, clouds{};
        float seconds{};
        bool wind{};
        float windStrength = 1.f;

        float amplitude() const
        {
            return windStrength * (mode == 1 ? 1.5f : 1.f);
        }

        glm::vec4 windParameters() const
        {
            // Gust fronts travel with the cloud layer, including in clear weather.
            return {glm::normalize(glm::vec2(15.f, -5.f)), amplitude(), seconds};
        }

        // Same shear as the drop trajectories. Higher surfaces have smaller Vulkan depth.
        static glm::mat4 projection()
        {
            glm::mat4 vp(0.f);
            vp[0][0] = vp[2][1] = 1.f / 32.f;
            vp[1][0] = .115f / 32.f;
            vp[1][1] = -.04f / 32.f;
            vp[1][2] = -1.f / 48.f;
            vp[3][2] = 40.f / 48.f;
            vp[3][3] = 1.f;
            return vp;
        }

        glm::vec4 cloudParameters() const
        {
            // Coverage bias, wind displacement in metres, optical thickness per metre.
            const float storm = mode == 1 ? 1.f : 0.f;
            return {clouds == 1 ? .48f : .76f, 15.f * seconds, -5.f * seconds, .022f + .012f * storm};
        }

        glm::vec4 parameters() const
        {
            // Benchmark time is fixed even for the saved camera. After rain the street stays wet.
            const float wetness = mode == 1 ? std::min(1.f, .45f + seconds * .16f) : 1.f;
            return {wetness, float(mode == 1), seconds, float(tile)};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro

#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>

#if defined(_WIN32)
extern "C" __declspec(dllimport) int __stdcall PlaySoundA(const char*, void*, unsigned int);
#pragma comment(lib, "winmm.lib")
#endif

namespace Eugenix::Vulkan::Tutorial::BrickGame
{
    constexpr float canvasWidth = 800.0f;
    constexpr float canvasHeight = 600.0f;

    inline void playTone(bool high)
    {
#if defined(_WIN32)
        // The asynchronous player keeps the memory pointer, so both WAVs have static lifetime.
        static const auto waves = []
        {
            constexpr int samples = 2400;
            std::array<std::array<uint8_t, 44 + samples>, 2> result{};
            for (int sound = 0; sound < 2; ++sound)
            {
                auto& wav = result[sound];
                const auto put32 = [&](int offset, uint32_t value)
                {
                    for (int i = 0; i < 4; ++i)
                        wav[offset + i] = uint8_t(value >> (i * 8));
                };
                const auto put16 = [&](int offset, uint16_t value)
                {
                    wav[offset] = uint8_t(value);
                    wav[offset + 1] = uint8_t(value >> 8);
                };
                wav[0] = 'R';
                wav[1] = 'I';
                wav[2] = 'F';
                wav[3] = 'F';
                put32(4, 36 + samples);
                wav[8] = 'W';
                wav[9] = 'A';
                wav[10] = 'V';
                wav[11] = 'E';
                wav[12] = 'f';
                wav[13] = 'm';
                wav[14] = 't';
                wav[15] = ' ';
                put32(16, 16);
                put16(20, 1);
                put16(22, 1);
                put32(24, 24000);
                put32(28, 24000);
                put16(32, 1);
                put16(34, 8);
                wav[36] = 'd';
                wav[37] = 'a';
                wav[38] = 't';
                wav[39] = 'a';
                put32(40, samples);
                for (int i = 0; i < samples; ++i)
                {
                    const float t = float(i) / 24000.0f;
                    const float envelope = 1.0f - float(i) / samples;
                    const float frequency = sound ? 660.0f : 400.0f;
                    wav[44 + i] = uint8_t(128.0f + 32.0f * envelope * std::sin(6.2831853f * frequency * t));
                }
            }
            return result;
        }();
        constexpr unsigned int flags = 0x0001 | 0x0002 | 0x0004; // async, no default sound, memory
        PlaySoundA(reinterpret_cast<const char*>(waves[high ? 1 : 0].data()), nullptr, flags);
#else
        (void)high;
#endif
    }

    struct Brick
    {
        glm::vec2 position;
        glm::vec2 size;
        glm::vec3 color;
        bool alive{true};
        bool solid{};
    };

    struct Particle
    {
        glm::vec2 position;
        glm::vec2 velocity;
        float life{};
    };

    struct Powerup
    {
        glm::vec2 position;
        bool active{};
    };
} // namespace Eugenix::Vulkan::Tutorial::BrickGame

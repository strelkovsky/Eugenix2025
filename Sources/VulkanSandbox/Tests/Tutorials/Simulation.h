#pragma once
#include <algorithm>
#include <array>
#include <glm/gtc/quaternion.hpp>
#include <GLFW/glfw3.h>

namespace Eugenix::Vulkan::Tutorial::GLMCameraTutorial
{
    class FirstPersonCamera
    {
      public:
        void Reset()
        {
            _position = glm::vec3(4.0f, 3.0f, 7.0f);
            _velocity = glm::vec3(0.0f);
            _yaw = 30.0f;
            _pitch = -20.0f;
            updateOrientation();
        }

        void Update(bool* keys, bool* buttons, float mouseX, float mouseY, float deltaTime)
        {
            if (buttons[GLFW_MOUSE_BUTTON_RIGHT])
            {
                _yaw -= mouseX * mouseSensitivity;
                _pitch = std::clamp(_pitch + mouseY * mouseSensitivity, -89.0f, 89.0f);
                updateOrientation();
            }

            const float dt = std::clamp(deltaTime, 0.0f, 0.1f);
            glm::vec3 direction(0.0f);
            if (keys[GLFW_KEY_W])
                direction += Forward();
            if (keys[GLFW_KEY_S])
                direction -= Forward();
            if (keys[GLFW_KEY_D])
                direction += Right();
            if (keys[GLFW_KEY_A])
                direction -= Right();
            if (keys[GLFW_KEY_E])
                direction += Up();
            if (keys[GLFW_KEY_Q])
                direction -= Up();

            if (glm::dot(direction, direction) > 0.0f)
            {
                direction = glm::normalize(direction);
                _velocity += direction * acceleration * dt;
            }
            else
            {
                _velocity *= std::exp(-damping * dt);
            }

            const float speedLimit = maxSpeed * (keys[GLFW_KEY_LEFT_SHIFT] ? boost : 1.0f);
            const float speed = glm::length(_velocity);
            if (speed > speedLimit)
            {
                _velocity *= speedLimit / speed;
            }
            _position += _velocity * dt;
        }

        glm::vec3 Position() const
        {
            return _position;
        }

        glm::vec3 Velocity() const
        {
            return _velocity;
        }

        glm::vec3 Forward() const
        {
            return _orientation * glm::vec3(0.0f, 0.0f, -1.0f);
        }

        glm::vec3 Right() const
        {
            return _orientation * glm::vec3(1.0f, 0.0f, 0.0f);
        }

        glm::vec3 Up() const
        {
            return _orientation * glm::vec3(0.0f, 1.0f, 0.0f);
        }

        float Yaw() const
        {
            return _yaw;
        }

        float Pitch() const
        {
            return _pitch;
        }

        glm::mat4 ViewMatrix() const
        {
            return glm::lookAt(_position, _position + Forward(), Up());
        }

        float acceleration{18.0f};
        float damping{5.0f};
        float maxSpeed{4.0f};
        float boost{3.0f};
        float mouseSensitivity{0.12f};

      private:
        void updateOrientation()
        {
            // Right-handed camera: local forward is -Z, with yaw around world Y.
            const auto yaw = glm::angleAxis(glm::radians(_yaw), glm::vec3(0.0f, 1.0f, 0.0f));
            const auto pitch = glm::angleAxis(glm::radians(_pitch), glm::vec3(1.0f, 0.0f, 0.0f));
            _orientation = glm::normalize(yaw * pitch);
        }

        glm::vec3 _position{4.0f, 3.0f, 7.0f};
        glm::vec3 _velocity{0.0f};
        glm::quat _orientation{1.0f, 0.0f, 0.0f, 0.0f};
        float _yaw{30.0f};
        float _pitch{-20.0f};
    };
} // namespace Eugenix::Vulkan::Tutorial::GLMCameraTutorial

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

#pragma once

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Eugenix::Scene
{
    class Camera
    {
    public:
        Camera() = default;

        explicit Camera(glm::vec3 position, float yaw = -90.0f, float pitch = 0.0f,
                        glm::vec3 worldUp = {0, 1, 0})
            : _position(position), _worldUp(worldUp)
        {
            SetAngles(yaw, pitch);
        }

        void SetPosition(glm::vec3 position)
        {
            _position = position;
        }

        // Degrees. Yaw starts on +X and increases towards +Z. Local forward is -Z.
        void SetAngles(float yaw, float pitch)
        {
            _yaw = yaw;
            _pitch = pitch;
            const auto heading = glm::angleAxis(glm::radians(-90.0f - yaw), glm::vec3(0, 1, 0));
            const auto tilt = glm::angleAxis(glm::radians(pitch), glm::vec3(1, 0, 0));
            const auto orientation = glm::normalize(heading * tilt);
            _forward = glm::normalize(orientation * glm::vec3(0, 0, -1));

            const auto side = glm::cross(_forward, _worldUp);
            // At a pole the yaw still defines a stable horizontal axis.
            _right = glm::dot(side, side) > 1.e-10f ? glm::normalize(side) : heading * glm::vec3(1, 0, 0);
            _up = glm::normalize(glm::cross(_right, _forward));
        }

        glm::vec3 Position() const { return _position; }
        glm::vec3 Forward() const { return _forward; }
        glm::vec3 Right() const { return _right; }
        glm::vec3 Up() const { return _up; }
        float Yaw() const { return _yaw; }
        float Pitch() const { return _pitch; }

        glm::mat4 View() const
        {
            return glm::lookAtRH(_position, _position + _forward, _up);
        }

    private:
        glm::vec3 _position{0};
        glm::vec3 _worldUp{0, 1, 0};
        glm::vec3 _forward{0, 0, -1};
        glm::vec3 _right{1, 0, 0};
        glm::vec3 _up{0, 1, 0};
        float _yaw{-90.0f};
        float _pitch{};
    };
} // namespace Eugenix::Scene

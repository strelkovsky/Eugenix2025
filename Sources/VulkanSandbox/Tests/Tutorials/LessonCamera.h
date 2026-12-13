#pragma once
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>
namespace Eugenix::Vulkan::Tutorial
{
    class Camera
    {

      public:
        Camera() : Camera(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 0.0f, 0.0f, 2.0f, 0.1f) {}
        Camera(glm::vec3 startPosition, glm::vec3 startUp, float startYaw, float startPitch,
               float startMoveSpeed, float startTurnSpeed)
        {
            m_Position = startPosition;
            m_WorldUp = startUp;
            m_Yaw = startYaw;
            m_Pitch = startPitch;
            m_Front = glm::vec3(0.0f, 0.0f, -1.0f);

            m_MoveSpeed = startMoveSpeed;
            m_TurnSpeed = startTurnSpeed;

            update();
        }

        void keyControl(bool* keys, float deltaTime)
        {
            float velocity = m_MoveSpeed * deltaTime;

            if (keys[GLFW_KEY_LEFT_SHIFT])
            {
                velocity *= m_SpeedBoost;
            }

            if (keys[GLFW_KEY_W] || keys[GLFW_KEY_UP])
            {
                m_Position += m_Front * velocity;
            }
            if (keys[GLFW_KEY_S] || keys[GLFW_KEY_DOWN])
            {
                m_Position -= m_Front * velocity;
            }
            if (keys[GLFW_KEY_A] || keys[GLFW_KEY_LEFT])
            {
                m_Position -= m_Right * velocity;
            }
            if (keys[GLFW_KEY_D] || keys[GLFW_KEY_RIGHT])
            {
                m_Position += m_Right * velocity;
            }
            if (keys[GLFW_KEY_Q])
            {
                m_Position -= m_Up * velocity;
            }
            if (keys[GLFW_KEY_E] || keys[GLFW_KEY_SPACE])
            {
                m_Position += m_Up * velocity;
            }
        }
        void mouseControl(bool* buttons, float xChange, float yChange)
        {
            if (buttons[GLFW_MOUSE_BUTTON_RIGHT])
            {
                m_Yaw += xChange * m_TurnSpeed;
                m_Pitch += yChange * m_TurnSpeed;

                update();
            }
        }

        glm::vec3 getCameraPosition()
        {
            return m_Position;
        }

        glm::vec3 getCameraDirection()
        {
            return glm::normalize(m_Front);
        }

        glm::mat4 CalculateViewMatrix()
        {
            glm::mat4 viewMatrix = glm::lookAt(m_Position, m_Position + m_Front, m_Up);
            return viewMatrix;
        }

        ~Camera() {}

      private:
        void update()
        {

            m_Front.x = cos(glm::radians(m_Yaw)) * cos(glm::radians(m_Pitch));
            m_Front.y = sin(glm::radians(m_Pitch));
            m_Front.z = sin(glm::radians(m_Yaw)) * cos(glm::radians(m_Pitch));
            m_Front = glm::normalize(m_Front);

            m_Right = glm::normalize(glm::cross(m_Front, m_WorldUp));
            m_Up = glm::normalize(glm::cross(m_Right, m_Front));
        }

      private:
        glm::vec3 m_Position;
        glm::vec3 m_Front;
        glm::vec3 m_Up;
        glm::vec3 m_Right;
        glm::vec3 m_WorldUp;

        float m_Yaw = 0.0f;
        float m_Pitch = 0.0f;
        float m_Roll = 0.0f;

        float m_MoveSpeed;
        float m_TurnSpeed;

        float m_SpeedBoost = 4.0f;
    };

} // namespace Eugenix::Vulkan::Tutorial

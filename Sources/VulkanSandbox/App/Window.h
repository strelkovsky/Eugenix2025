#pragma once

#include <string>
#include <vector>

#include "Engine/Core/Platform.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include "Engine/Core/Log.h"

namespace Eugenix
{
	struct WindowConfig
	{
		std::string title{ "Eugenix Vulkan" };
		int width{ 1920 };
		int height{ 1080 };
		bool automated{};
	};

	// TODO : use Platform name instead of window. Platfowm will be incapsulate window & input.
	class Window
	{
	public:
		Window() = default;
		Window(const Window&) = delete;
		Window& operator=(const Window&) = delete;

		bool Init(const WindowConfig& config)
		{
			glfwSetErrorCallback([](int, const char* desc) noexcept { LogError("GLFW error: {}", desc); });

			if (!glfwInit())
			{
				LogError("Failed to initialize GLFW.");
				return false;
			}

			glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
			glfwWindowHint(GLFW_RESIZABLE, !config.automated);
			glfwWindowHint(GLFW_FOCUSED, !config.automated);
			glfwWindowHint(GLFW_FOCUS_ON_SHOW, !config.automated);

			GLFWmonitor* monitor = glfwGetPrimaryMonitor();
			if (monitor == nullptr)
			{
				LogError("No Monitor detected\n");
				glfwTerminate();
				return false;
			}

			const GLFWvidmode* videoMode = glfwGetVideoMode(monitor);
			if (videoMode == nullptr)
			{
				LogError("Failed to get monitor video mode.");
				glfwTerminate();
				return false;
			}

			_window = glfwCreateWindow(config.width, config.height, config.title.data(), nullptr, nullptr);
			if (!_window)
			{
				LogError("Failed to create GLFW window.");
				glfwTerminate();
				return false;
			}

			int xSize{};
			int ySize{};
			glfwGetFramebufferSize(_window, &xSize, &ySize);
			_width = static_cast<uint32_t>(xSize);
			_height = static_cast<uint32_t>(ySize);

			int monitorLeft{};
			int monitorTop{};
			glfwGetMonitorPos(monitor, &monitorLeft, &monitorTop);

			glfwSetWindowPos(_window,
				videoMode->width / 2 - static_cast<int>(_width) / 2 + monitorLeft,
				videoMode->height / 2 - static_cast<int>(_height) / 2 + monitorTop);

			glfwSetWindowUserPointer(_window, this);

			glfwSetFramebufferSizeCallback(_window, framebufferResizeCallback);
			glfwSetKeyCallback(_window, keyCallback);
			
			return true;
		}

		void Shutdown()
		{
			glfwDestroyWindow(_window);
			_window = nullptr;
			glfwTerminate();
		}

		bool ShouldClose() const
		{
			return glfwWindowShouldClose(_window) == GLFW_TRUE;
		}

		void Update()
		{
			glfwPollEvents();
		}

		std::vector<const char*> RequiredExtensions() const
		{
			uint32_t glfwExtensionCount{};
			const auto glfwExtensions = glfwGetRequiredInstanceExtensions(&glfwExtensionCount);

			if (!glfwExtensions)
				return {};
			return std::vector<const char*>(glfwExtensions, glfwExtensions + glfwExtensionCount);
		}

		GLFWwindow* GetGLFWWindow() const { return _window; }
		uint32_t GetWidth() const { return _width; }
		uint32_t GetHeight() const { return _height; }

		bool WasResized() const { return _framebufferResized; }
		void ResetResizeFlag() { _framebufferResized = false; }

	private:
		GLFWwindow* _window{ nullptr };
		uint32_t _width{ 0 };
		uint32_t _height{ 0 };
		bool _framebufferResized{ false };

		static void framebufferResizeCallback(GLFWwindow* window, int width, int height)
		{
			auto* winClass = static_cast<Window*>(glfwGetWindowUserPointer(window));
			if (winClass)
			{
				winClass->_framebufferResized = true;
				winClass->_width = static_cast<uint32_t>(width);
				winClass->_height = static_cast<uint32_t>(height);
			}
		}

		static void keyCallback(GLFWwindow* window, int key, int scancode, int action, int mods)
		{
			auto* winClass = static_cast<Window*>(glfwGetWindowUserPointer(window));
			if (winClass)
			{
				if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
				{
					glfwSetWindowShouldClose(winClass->_window, true);
				}
			}
		}
	};
} // namespace Eugenix

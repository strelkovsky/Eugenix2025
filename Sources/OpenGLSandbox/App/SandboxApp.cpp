#include <imgui.h>
#include <imgui/backends/imgui_impl_glfw.h>
#include <imgui/backends/imgui_impl_opengl3.h>

#include "SandboxApp.h"
#include "SandboxCommon/UI/RenderQueuePanel.h"

#include "Render/Debug/LineOverlay.h"
#include "Render/OpenGL/EugenixGL.h"
#include "Render/OpenGL/Pipeline.h"

#include "Engine/CompileConfig.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Platform.h"
#include "Engine/Core/Time.h"

namespace
{
#if EUGENIX_DEBUG
	void debugCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, GLchar const* message, void const* user_param)
	{
		if (id == 131185) // Filter out NVIDIA "Buffer detailed info"
			return;
		if (id == 131218) // Filter out NVIDIA "Fragment Shader is going to be recompiled"
			return;

		auto source_str = [source]() -> std::string {
			switch (source)
			{
			case GL_DEBUG_SOURCE_API: return "API";
			case GL_DEBUG_SOURCE_WINDOW_SYSTEM: return "WINDOW SYSTEM";
			case GL_DEBUG_SOURCE_SHADER_COMPILER: return "SHADER COMPILER";
			case GL_DEBUG_SOURCE_THIRD_PARTY:  return "THIRD PARTY";
			case GL_DEBUG_SOURCE_APPLICATION: return "APPLICATION";
			case GL_DEBUG_SOURCE_OTHER: return "OTHER";
			default: return "UNKNOWN";
			}
			}();

		auto type_str = [type]() {
			switch (type)
			{
			case GL_DEBUG_TYPE_ERROR: return "ERROR";
			case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: return "DEPRECATED_BEHAVIOR";
			case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: return "UNDEFINED_BEHAVIOR";
			case GL_DEBUG_TYPE_PORTABILITY: return "PORTABILITY";
			case GL_DEBUG_TYPE_PERFORMANCE: return "PERFORMANCE";
			case GL_DEBUG_TYPE_MARKER:  return "MARKER";
			case GL_DEBUG_TYPE_OTHER: return "OTHER";
			default: return "UNKNOWN";
			}
			}();

		auto severity_str = [severity]() {
			switch (severity) {
			case GL_DEBUG_SEVERITY_NOTIFICATION: return "NOTIFICATION";
			case GL_DEBUG_SEVERITY_LOW: return "LOW";
			case GL_DEBUG_SEVERITY_MEDIUM: return "MEDIUM";
			case GL_DEBUG_SEVERITY_HIGH: return "HIGH";
			default: return "UNKNOWN";
			}
			}();

		// TODO use different log levels
		Eugenix::LogError("{}, {}, {}, {} {}", source_str, type_str, severity_str, id, message);
	}
#endif // EUGENIX_DEBUG
}

namespace Eugenix
{
	SandboxApp::SandboxApp(int width, int height)
		: _width(width)
		, _height(height)
	{
	}

	int SandboxApp::Run()
	{
#if EUGENIX_PLATFORM_WINDOWS &&  EUGENIX_DEBUG
		_CrtSetDbgFlag(_CRTDBG_LEAK_CHECK_DF | _CRTDBG_ALLOC_MEM_DF);
		_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
		_CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif

		if (!initRuntime())
		{
			LogError("Failed to init runtime");
			return EXIT_FAILURE;
		}

		bool initialized = false;
		try
		{
			initialized = true;
			if (!onInit())
				throw std::runtime_error("Failed to init client app");

		auto lastTime = Time::Clock::now();
		auto fpsTime = lastTime;
		int frameCount = 0;
#if EUGENIX_DEBUG_UI_ENABLED
		Sandbox::UI::RenderQueuePanel queuePanel;
		Render::OpenGL::LineOverlay queueLines;
#endif

		while (!glfwWindowShouldClose(_window))
		{
			auto currentTime = Time::Clock::now();
			Time::Duration deltaTime = currentTime - lastTime;
			lastTime = currentTime;

			glfwPollEvents();
			if (_width <= 0 || _height <= 0) { glfwWaitEvents(); lastTime = Time::Clock::now(); continue; }

			_queueStats = { .sortOpaque = _queueStats.sortOpaque, .autoInstance = _queueStats.autoInstance,
			                .frustumCulling = _queueStats.frustumCulling };
			onUpdate(deltaTime.count());
			_stateCache.BeginFrame();
			onRender();

#if EUGENIX_DEBUG_UI_ENABLED
			queueLines.Draw(_queueDebug);
			ImGui_ImplOpenGL3_NewFrame();
			ImGui_ImplGlfw_NewFrame();
			ImGui::NewFrame();

			onDebugUI();
			queuePanel.draw(_queueStats, _stateCache.stats, _queueDebug);

			ImGui::Render();
			ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
#endif EUGENIX_DEBUG_UI_ENABLED

			glfwSwapBuffers(_window);

			frameCount++;
			if (Time::Duration(currentTime - fpsTime).count() >= 1.0f)
			{
				float fps = static_cast<float>(frameCount);
				std::ostringstream title;
				title << "EugenixSandbox - FPS: " << std::fixed << std::setprecision(1) << fps
					<< " | Frame Time: " << std::setprecision(3) << (deltaTime.count() * 1000.0f) << " ms";
				glfwSetWindowTitle(_window, title.str().c_str());

				frameCount = 0;
				fpsTime = currentTime;
			}
		}

		initialized = false;
		onCleanup();
		}
		catch (...)
		{
			if (initialized)
			{
				try { onCleanup(); } catch (...) {}
			}
#if EUGENIX_DEBUG_UI_ENABLED
			ImGui_ImplOpenGL3_Shutdown();
			ImGui_ImplGlfw_Shutdown();
			ImGui::DestroyContext();
#endif
			glfwTerminate();
			_window = nullptr;
			throw;
		}

#if EUGENIX_DEBUG_UI_ENABLED
		ImGui_ImplOpenGL3_Shutdown();
		ImGui_ImplGlfw_Shutdown();
		ImGui::DestroyContext();
#endif

		glfwTerminate();
		_window = nullptr;

		return EXIT_SUCCESS;
	}

	bool SandboxApp::initRuntime()
	{
		if (glfwInit() != GLFW_TRUE)
		{
			LogError("Failed to init GLFW");
			glfwTerminate();
			return false;
		}

		glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
		glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 6);
		glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#if EUGENIX_DEBUG
		glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif

		_window = glfwCreateWindow(_width, _height, "EugenixSandbox", nullptr, nullptr);
		if (_window == nullptr)
		{
			LogError("Failed to create GLFW window");
			glfwTerminate();
			return false;
		}

		glfwSetInputMode(_window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

		glfwSetWindowUserPointer(_window, this);

		for (size_t i = 0; i < 1024; i++)
			_keys[i] = false;

		for (size_t i = 0; i < 32; i++)
			_buttons[i] = false;

		_mouseFirstMoved = true;
		_mouseCursorAboveWindow = false;

		glfwSetKeyCallback(_window, [](GLFWwindow* window, int key, int code, int action, int mode)
			{
#if EUGENIX_DEBUG_UI_ENABLED
				if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureKeyboard && action != GLFW_RELEASE) return;
#endif
				if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
				{
					glfwSetWindowShouldClose(window, true);
				}

				if (key == GLFW_KEY_TAB && action == GLFW_PRESS)
				{
					//Render::OpenGL::Pipeline::EnableSolidMode();
					//Render::OpenGL::Pipeline::EnableLinesMode();
				}

				auto* self = static_cast<SandboxApp*>(glfwGetWindowUserPointer(window));
				if (self)
				{
					if (key >= 0 && key < 1024)
					{
						if (action == GLFW_PRESS)
						{
							self->_keys[key] = true;
							//printf("Key pressed: %d\n", key);
						}
						else if (action == GLFW_RELEASE)
						{
							self->_keys[key] = false;
							//printf("Key released: %d\n", key);
						}
					}

					self->onKeyHandle(key, code, action, mode);
				}
			});

		glfwSetCursorPosCallback(_window, [](GLFWwindow* window, double xpos, double ypos)
			{
				auto* self = static_cast<SandboxApp*>(glfwGetWindowUserPointer(window));
				if (self)
				{
					if (self->_mouseFirstMoved)
					{
						self->_lastX = (GLfloat)xpos;
						self->_lastY = (GLfloat)ypos;
						self->_mouseFirstMoved = false;
					}

#if EUGENIX_DEBUG_UI_ENABLED
					if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse)
					{
						self->_lastX = (GLfloat)xpos; self->_lastY = (GLfloat)ypos;
						return;
					}
#endif
					self->_xChange += (GLfloat)xpos - self->_lastX;
					self->_yChange += self->_lastY - (GLfloat)ypos;

					self->_lastX = (GLfloat)xpos;
					self->_lastY = (GLfloat)ypos;

					//printf("x:%.2f, y:%.2f\n", xChange, yChange);

					self->onMouseHandle(xpos, ypos);
				}
			});

		glfwSetMouseButtonCallback(_window, [](GLFWwindow* window, int button, int action, int mods)
			{
#if EUGENIX_DEBUG_UI_ENABLED
				if (ImGui::GetCurrentContext() && ImGui::GetIO().WantCaptureMouse && action != GLFW_RELEASE) return;
#endif
				auto* self = static_cast<SandboxApp*>(glfwGetWindowUserPointer(window));
				if (self)
				{
					if (button >= 0 && button < 32)
					{
						if (action == GLFW_PRESS)
						{
							self->_buttons[button] = true;
							//printf("Mouse button pressed: %d\n", button);
						}
						else if (action == GLFW_RELEASE)
						{
							self->_buttons[button] = false;
							//printf("Mouse button released: %d\n", button);
						}
					}

					self->onMouseButtonHandle(button, action, mods);
				}
			});

		glfwSetFramebufferSizeCallback(_window, [](GLFWwindow* window, int width, int height)
			{
				auto* self = static_cast<SandboxApp*>(glfwGetWindowUserPointer(window));
				if (self)
				{
					self->_width = width;
					self->_height = height;

					if (width > 0 && height > 0) self->onResize();
				}
			});

		glfwMakeContextCurrent(_window);
		glfwGetFramebufferSize(_window, &_width, &_height);

		if (!Render::OpenGL::Init())
		{
			LogError("Failed to init OpenGL!");
			glfwTerminate();
			_window = nullptr;
			return false;
		}

		LogInfo("OpenGL Renderer : {}", (const char*)glGetString(GL_RENDERER));
		LogInfo("OpenGL Vendor   : {}", (const char*)glGetString(GL_VENDOR));
		LogInfo("OpenGL Version  : {}", (const char*)glGetString(GL_VERSION));
		LogInfo("GLSL Version    : {}", (const char*)glGetString(GL_SHADING_LANGUAGE_VERSION));

		// TODO : log it
		glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY, &_renderCaps.maxAnisotropy);
		glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES, &_renderCaps.maxSamples);
		glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &_renderCaps.maxSamplers);

		//Render::OpenGL::Pipeline::Enable(Render::PipelineFeature::GL_FRAMEBUFFER_SRGB);
		glEnable(GL_FRAMEBUFFER_SRGB);

#if EUGENIX_DEBUG
		// TODO : нужно ли это, учитывая строки ниже?


		glEnable(GL_DEBUG_OUTPUT);
		glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
		glDebugMessageCallback(debugCallback, nullptr);
		// TODO : 
		//glDebugMessageControl(......);
#endif // EUGENIX_DEBUG

#if EUGENIX_DEBUG_UI_ENABLED

		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ImGuiIO& io = ImGui::GetIO(); (void)io;
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

		ImGui::StyleColorsDark();

		if (!ImGui_ImplGlfw_InitForOpenGL(_window, true))
		{
			ImGui::DestroyContext(); glfwTerminate(); _window = nullptr; return false;
		}
		if (!ImGui_ImplOpenGL3_Init("#version 330"))
		{
			ImGui_ImplGlfw_Shutdown(); ImGui::DestroyContext(); glfwTerminate(); _window = nullptr; return false;
		}
#endif // EUGENIX_DEBUG_UI_ENABLED

		return true;
	}
} // namespace Eugenix
#pragma once

#include "App/SandboxApp.h"
#include "Engine/Assets/DecodedImage.h"
#include "Render/OpenGL/ShaderProgram.h"

namespace
{
	class MeshQ
	{
	public:
		static MeshQ* Instance()
		{
			static MeshQ* Tmesh = new MeshQ;
			return Tmesh;
		}

		bool Initialize()
		{
			unsigned int buffer;
			glGenBuffers(1, &buffer);
			glBindBuffer(GL_ARRAY_BUFFER, buffer);
			glBufferData(GL_ARRAY_BUFFER, 6 * sizeof(float), &positions, GL_STATIC_DRAW);

			glGenVertexArrays(1, &_vao);
			glBindVertexArray(_vao);

			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(float) * 2, 0);

			return true;
		}

		void DrawTriangle()
		{
			glBindVertexArray(_vao);
			glDrawArrays(GL_TRIANGLES, 0, 3);
		}
	private:
		float positions[6] =
		{
			-0.5f, -0.5f,
			 0.5f, -0.5f,
			 0.0f, 0.5f
		};

		GLuint _vao;
	};
}

namespace Eugenix
{
	class SpidexEngineApp final : public SandboxApp
	{
	public:
		SpidexEngineApp() : SandboxApp(1920, 1080) {}
	protected:

		bool onInit() override
		{
			ImGuiIO io = ImGui::GetIO();

			io.Fonts->AddFontFromFileTTF("Fonts/comic.ttf", 16.0f);
			io.Fonts->Build();

			MeshQ::Instance()->Initialize();

			_shader = MakeProgramFromFiles("Shaders/simple_pos.vert", "Shaders/simple_pos.frag");

			auto logo = Assets::LoadImage("Textures/logo.png", Assets::ImageChannels::RGBA);
			if (!logo)
			{
				LogError("{}", logo.error());
				return false;
			}
			GLFWimage icon{logo->width, logo->height, logo->pixels.get()};
			glfwSetWindowIcon(WindowHandle(), 1, &icon);

			return true;
		}

		void onRender() override
		{
			glClearColor(_color[0], _color[1], _color[2], 1.0f);
			glClear(GL_COLOR_BUFFER_BIT);

			_shader.Bind();
			MeshQ::Instance()->DrawTriangle();
		}

		void onDebugUI() override
		{
			static float f = 0.0f;
			ImGui::Text("Spidex Engine %dd", 3);
			ImGui::Button("Save");

			ImGui::Text("string");
			ImGui::SliderFloat("float", &f, 0.0f, 1.0f);

			ImGui::ColorEdit3("Color", _color);

			ImGui::Begin("Spidex");
			ImGui::End();

			drawMainMenu();
			drawConsole();

		}
	private:
		Render::OpenGL::ShaderProgram _shader;

		void drawMainMenu()
		{
			ImGui::BeginMainMenuBar();
			if (ImGui::BeginMenu("File"))
			{
				if (ImGui::MenuItem("Creat Scean"))
				{

				}
				if (ImGui::MenuItem("Open Scean"))
				{

				}
				ImGui::Separator();
				if (ImGui::MenuItem("Save Scean"))
				{

				}
				if (ImGui::MenuItem("Creat Scean"))
				{

				}
				ImGui::Separator();
				if (ImGui::MenuItem("Exit"))
				{
					glfwSetWindowShouldClose(WindowHandle(), true);
				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Edit"))
			{
				if (ImGui::MenuItem("Cut"))
				{

				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("View"))
			{
				if (ImGui::MenuItem("Hi"))
				{

				}
				ImGui::EndMenu();
			}
			if (ImGui::BeginMenu("Help"))
			{
				if (ImGui::MenuItem("Hi"))
				{

				}
				ImGui::EndMenu();
			}

			ImGui::EndMainMenuBar();
		}

		const int CONSOLE_PANEL_HEIGHT = 200;

		void drawConsole()
		{
			ImGui::Begin("Output Console", nullptr,
				ImGuiWindowFlags_::ImGuiWindowFlags_NoResize |
				ImGuiWindowFlags_::ImGuiWindowFlags_NoMove |
				ImGuiWindowFlags_::ImGuiWindowFlags_NoCollapse);
			auto WindowPos = ImVec2(0, height() - CONSOLE_PANEL_HEIGHT - 25); // set the height of the concol window
			auto WindowSize = ImVec2(width(), CONSOLE_PANEL_HEIGHT);

			ImGui::SetWindowPos("Output Console", WindowPos);
			ImGui::SetWindowSize("Output Console", WindowSize);
			ImGuiIO io = ImGui::GetIO();

			// ImGui::Text("App average %.3f ms/frame (%.1f FPS)", 1000.0f / io.Framerate);
			ImGui::Text("Mouse pos X %.3f Mouse pos Y %.3f", io.MousePos.x, io.MousePos.y);

			ImGui::End();
			// needs to be resized on window resize
		}

		float _color[3] = { 0.0f, 0.0f, 0.0f };
	};
} // namespace Eugenix

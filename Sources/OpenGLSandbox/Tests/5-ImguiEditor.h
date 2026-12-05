#pragma once

#include <memory>
#include <vector>

#include <imgui/imgui.h>

#include "App/SandboxApp.h"

#include "Render/OpenGL/Commands.h"

namespace
{
	// вероятно все это говно удалить и вставить докинг от Nathan
	enum struct EditorTabType
	{
		None = 0,
		Viewport,
		Hierarchy,
		Console
	};

	class Editor;
	class EditorTab
	{
	protected:
		Editor* editor;

		std::string title = "Unnamed Tab";
		int flags = ImGuiWindowFlags_NoCollapse;

		float width;
		float height;

	public:
		EditorTab() = delete;
		EditorTab(Editor* owner)
		{
			editor = owner;
		}
		virtual ~EditorTab()
		{
			editor = nullptr;
		}

		virtual void Tick() { }

		virtual EditorTabType GetType() const
		{
			return EditorTabType::None;
		}
	};

	class Editor
	{
	private:
		std::vector<std::shared_ptr<EditorTab>> tabs;
		ImGuiWindowFlags windowFlags;

	public:
		Editor()
		{
			//tabs.emplace_back(std::make_shared<MainMenuBar>(this));
			//tabs.emplace_back(std::make_shared<Viewport>(this));
			//tabs.emplace_back(std::make_shared<Inspector>(this));
			//tabs.emplace_back(std::make_shared<Console>(this));
			//tabs.emplace_back(std::make_shared<Hierarchy>(this));
		}

		void Draw() { }
	};
}

namespace Eugenix
{
	class ImguiEditorApp final : public SandboxApp
	{
	protected:
		bool onInit() override
		{
		

			return true;
		}

		void onRender() override
		{
			Render::OpenGL::Commands::Viewport(0, 0, width(), height());
			Render::OpenGL::Commands::Clear(Render::ClearFlags::Color);
		}

		void onDebugUI() override
		{ 
		}
	private:
	};
} // namespace Eugenix

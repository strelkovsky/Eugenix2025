#pragma once

#include "Core/Log.h"

#include "App/SandboxApp.h"
#include "Assets/Image.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/Pipeline.h"
#include "TestUtils.h"

#include "Render/Debug/DebugDrawer.h"

#include <glm/gtc/matrix_transform.hpp>

#include <unordered_map>
#include <vector>

namespace Eugenix
{
	class DebugDrawerApp final : public SandboxApp
	{
	protected:
		bool onInit() override
		{
			if (!Render::DebugDraw::Init())
				return false;

			Render::OpenGL::Pipeline::Enable(Render::PipelineFeature::DepthTest);

			_camera = Camera(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 2.0f, 0.1f);

			glClearColor(0.5f, 0.5f, 0.5f, 1.0f);

			return true;
		}

		void onCleanup() override
		{
			Render::DebugDraw::Cleanup();
		}

		void onUpdate(float deltaTime) override
		{
			_camera.keyControl(getKeys(), deltaTime);
			_camera.mouseControl(getMouseButtons(), getXChange(), getYChange());
		}

		void onRender() override
		{
			Render::OpenGL::Commands::Viewport(0, 0, width(), height());
			Render::OpenGL::Commands::Clear(Render::ClearFlags::Color | Render::ClearFlags::Depth);

			glm::mat4 projection = glm::perspective(45.0f, (GLfloat)width() / (GLfloat)height(), 0.1f, 100.0f);

			Render::DebugDraw::DrawLine({ 0.0f, 0.0f, 0.0f }, { -10.0f, 2.0f, 5.0f }, RED);
			Render::DebugDraw::Flush(projection * _camera.CalculateViewMatrix());
		}

	private:
		Camera _camera{};
	};
} // namespace Eugenix
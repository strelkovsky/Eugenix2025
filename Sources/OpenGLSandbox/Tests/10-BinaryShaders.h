#pragma once

// STD headers
#include <iostream>

// ThirdParty headers
#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "TestUtils.h"

// Engine headers
#include "Engine/IO/IO.h"

// Sandbox headers
#include "App/SandboxApp.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "Render/Types.h"
#include "Render/Utils/ShaderConverter.h"

namespace Eugenix
{
	class BinadyShadersSuareApp final : public SandboxApp
	{
	protected:
		bool onInit() override
		{
			Render::ShaderConverter::ConvertFile("Shaders/simple_pos.vert", "Shaders/Bin");
			Render::ShaderConverter::ConvertFile("Shaders/simple_pos.frag", "Shaders/Bin");

			const std::vector<float> square_vertices
			{
				-0.5f, -0.5f, 0.0f,
				 0.5f, -0.5f, 0.0f,
				-0.5f,  0.5f, 0.0f,
				 0.5f,  0.5f, 0.0f
			};

			const std::vector<uint32_t> square_elements
			{
				0, 1, 2,
				1, 2, 3
			};

			constexpr Render::Attribute position_attribute{ 0, 3, Render::DataType::Float, GL_FALSE,  0 };

			_squareVbo.Create();
			_squareVbo.Storage(Core::MakeData(std::span{ square_vertices }));

			_squareEbo.Create();
			_squareEbo.Storage(Core::MakeData(std::span{ square_elements }));

			_squareVao.Create();
			_squareVao.AttachVertices(0,_squareVbo, sizeof(float) * 3);
			_squareVao.AttachIndices(_squareEbo);
			_squareVao.Attribute(position_attribute);

			_squareProgram = Eugenix::MakeProgramFromFiles("Shaders/Bin/simple_pos.vert.spv", "Shaders/Bin/simple_pos.frag.spv");

			Render::OpenGL::Commands::Clear(0.2f, 0.3f, 0.3f);

			return true;
		}

		void onRender() override
		{
			Render::OpenGL::Commands::Viewport(0, 0, width(), height());
			Render::OpenGL::Commands::Clear(Render::ClearFlags::Color);

			_squareProgram.Bind();

			_squareVao.Bind();

			Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, 6, Render::DataType::UInt);
		}

		void onCleanup() override
		{
			_squareProgram.Destroy();

			_squareVao.Destroy();
			_squareVbo.Destroy();
			_squareEbo.Destroy();
		}

	private:
		Render::OpenGL::VertexArray _squareVao{};
		Render::OpenGL::Buffer _squareVbo{};
		Render::OpenGL::Buffer _squareEbo{};

		Render::OpenGL::ShaderProgram _squareProgram{};
	};
}
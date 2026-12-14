#pragma once

#include <cstdio>
#include <span>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <stb_image.h>

#include "Engine/IO/IO.h"
#include "SandboxCommon/Camera/LessonCamera.h"

#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"

const int MAX_POINT_LIGHTS = 3;
const int MAX_SPOT_LIGHTS = 3;

// TMP bridge beetween tests & sandbox sources
namespace Eugenix
{
	namespace UBO
	{
		struct Camera
		{
			glm::mat4 view;
			glm::mat4 proj;
		};

		struct Material
		{
			glm::vec3 color;
		};
	}

	class Camera : public Sandbox::LessonCamera
	{
	public:
		using LessonCamera::LessonCamera;

		void keyControl(const bool* keys, float deltaTime)
		{
			LessonCamera::keyControl(keys, deltaTime);
			if (keys[GLFW_KEY_L])
			{
				const auto position = getCameraPosition();
				const auto direction = getCameraDirection();
				std::printf("Camera Position X: %.2f Y: %.2f Z: %.2f\n", position.x, position.y, position.z);
				std::printf("Camera Direction X: %.2f Y: %.2f Z: %.2f\n", direction.x, direction.y, direction.z);
			}
		}
	};

	Render::OpenGL::ShaderStage CreateStage(std::string_view source, Render::ShaderStageType type)
	{
		Render::OpenGL::ShaderStage stage{ type };
		stage.Create();
		try { stage.CompileGLSL(source); } catch (...) { stage.Destroy(); throw; }
		return stage;
	}

	Render::OpenGL::ShaderStage CreateStage(const std::vector<char>& source, Render::ShaderStageType type)
	{
		Render::OpenGL::ShaderStage stage{ type };
		stage.Create();
		try { stage.SpecializeSPIRV(source); } catch (...) { stage.Destroy(); throw; }
		return stage;
	}

	inline Render::OpenGL::ShaderProgram MakeShaderProgram(std::string_view vsSource, std::string_view fsSource)
	{
		auto vs = CreateStage(vsSource, Render::ShaderStageType::Vertex);
		try
		{
			auto fs = CreateStage(fsSource, Render::ShaderStageType::Fragment);
			Render::OpenGL::ShaderProgram p;
			try { p.Create(); p.AttachStage(vs).AttachStage(fs).Build(); }
			catch (...) { p.Destroy(); fs.Destroy(); throw; }
			vs.Destroy(); fs.Destroy();
			return p;
		}
		catch (...) { vs.Destroy(); throw; }
	}

	inline Render::OpenGL::ShaderProgram MakeShaderProgram(const std::vector<char>& vsSource, const std::vector<char>& fsSource)
	{
		auto vs = CreateStage(vsSource, Render::ShaderStageType::Vertex);
		try
		{
			auto fs = CreateStage(fsSource, Render::ShaderStageType::Fragment);
			Render::OpenGL::ShaderProgram p;
			try { p.Create(); p.AttachStage(vs).AttachStage(fs).Build(); }
			catch (...) { p.Destroy(); fs.Destroy(); throw; }
			vs.Destroy(); fs.Destroy();
			return p;
		}
		catch (...) { vs.Destroy(); throw; }
	}

	inline Render::OpenGL::ShaderProgram MakeProgramFromFiles(const std::filesystem::path& vsPath, const std::filesystem::path& fsPath)
	{
		const bool vsSpv = (vsPath.extension() == ".spv");
		const bool fsSpv = (fsPath.extension() == ".spv");
		if (vsSpv != fsSpv)
			throw std::runtime_error("VS/FS format mismatch: both must be .spv or both must be GLSL.");

		if (vsSpv)
		{
			auto vsData = IO::File::ReadBinary(vsPath);
			auto fsData = IO::File::ReadBinary(fsPath);

			return MakeShaderProgram(vsData, fsData);
		}
		else
		{
			auto vsData = IO::File::ReadText(vsPath);
			auto fsData = IO::File::ReadText(fsPath);

			return MakeShaderProgram(
				std::string_view{ vsData.data(), vsData.size() },
				std::string_view{ fsData.data(), fsData.size() }
			);
		}
	}

	// Helpers

	inline int ComponentsFromGLType(GLenum t)
	{
		switch (t) {
		case GL_FLOAT: case GL_INT: case GL_UNSIGNED_INT: case GL_DOUBLE: return 1;
		case GL_FLOAT_VEC2: case GL_INT_VEC2: case GL_UNSIGNED_INT_VEC2: case GL_DOUBLE_VEC2: return 2;
		case GL_FLOAT_VEC3: case GL_INT_VEC3: case GL_UNSIGNED_INT_VEC3: case GL_DOUBLE_VEC3: return 3;
		case GL_FLOAT_VEC4: case GL_INT_VEC4: case GL_UNSIGNED_INT_VEC4: case GL_DOUBLE_VEC4: return 4;
		default:
			throw std::runtime_error("Unsupported GLSL attribute type");
		}
	}


	inline uint32_t BytesPerComponent(Render::DataType dt) 
	{
		switch (dt) {
		case Render::DataType::Float: return 4;
		case Render::DataType::UInt:   return 4;
		default: return 0;
		}
	}

	Render::Attribute AttributeFromShader(const Render::OpenGL::AttribInfo& attribInfo, uint32_t currentOffset = 0)
	{
		Render::Attribute attrib;
		attrib.normalized = false;
		attrib.index = attribInfo.location;

		attrib.type = Render::OpenGL::to_native_type(attribInfo.type) ;
		attrib.size = ComponentsFromGLType(attribInfo.type);

		attrib.offset = currentOffset;

		return attrib;
	}
}

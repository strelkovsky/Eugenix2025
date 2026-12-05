#pragma once

#include <json11/json11.hpp>

#include "App/SandboxApp.h"
#include "Core/Log.h"
#include "IO/IO.h"

#include "Render/OpenGL/ShaderProgram.h"

#include "Tests/TestUtils.h"

using namespace json11;

namespace
{
	std::unordered_map<std::string_view, Eugenix::Render::OpenGL::ShaderProgram> m_shaders;
}

namespace Eugenix
{
	class ShaderEnvTest : public SandboxApp
	{
	protected:
		bool onInit() override
		{
			const char* path = "ShaderEnv/shaders.json";

			auto shadersData = Eugenix::IO::File::ReadText(path);
			const char* rawData = shadersData.data();

			std::string err;
			Json jsonShaders = Json::parse(rawData, err);
			if (!err.empty())
			{
				Eugenix::LogError("Failed to read shader config ({}): {}", path, err);
			}

			assert(jsonShaders.is_object());
			const Json::object& shaders = jsonShaders.object_items();
			for (auto& it : shaders) 
			{
				const Json& shaderFiles = it.second["shaders"];
				std::string file;

				m_shaders.emplace(it.first, Eugenix::Render::OpenGL::ShaderProgram{});
				auto pipeline = m_shaders[it.first];

				pipeline.Create();

				std::string headerText = "#version 460 core\n"; // TODO : dynamically?..
				headerText += IO::File::ReadText("ShaderEnv/extensions.glsl").data();

				const Json& defines = it.second["defines"];
				if (!defines.is_null())
				{
					assert(defines.is_array());
					printf("shader %s has defines:\n", it.first.c_str());
					for (size_t i = 0; i < defines.array_items().size(); ++i) 
					{
						const Json& def = defines[i];
						assert(def.is_string());
						printf("\t%s\n", def.string_value().c_str());
						headerText += "#define " + def.string_value() + " 1\n";
					}
				}

				// see uniforms_sample.glsl
				headerText += IO::File::ReadText("ShaderEnv/uniforms.glsl").data();
				headerText += "\n";
				


				file = shaderFiles["vert"].string_value();
				if (!file.empty())
				{
					auto sourceData = headerText + IO::File::ReadText("ShaderEnv/sources/"+file).data();
					sourceData += "\n";
					const char* source = sourceData.c_str();

					printf("\nfinal source (%s) : \n%s", file.c_str(), source);

					auto stage = CreateStage(source, Render::ShaderStageType::Vertex);
					pipeline.AttachStage(stage);
				}
				file = shaderFiles["frag"].string_value();
				if (!file.empty())
				{
					const auto sourceData = headerText + IO::File::ReadText("ShaderEnv/sources/" + file).data();
					const char* source = sourceData.c_str();

					auto stage = CreateStage(source, Render::ShaderStageType::Fragment);
					pipeline.AttachStage(stage);
				}

				pipeline.Build();

				int i = 0;

				//m_shaderNames[it.first] = m_shaders.size() - 1;
				//logDebug("Shader \"%s\" initialized as %d (shader mask: %d%d%d%d%d)",
				//	it.first.c_str(),
				//	program.id,
				//	program.has(VERTEX_SHADER),
				//	program.has(FRAGMENT_SHADER),
				//	program.has(GEOMETRY_SHADER),
				//	program.has(TESS_CONTROL_SHADER),
				//	program.has(TESS_EVALUATION_SHADER)
				//);
			}

			return true;
		}

	private:
	};
}
#pragma once

#include <array>
#include <span>

#include "Tests/TextureUpload.h"
#include "Render/Mesh.h"
#include "Render/Vertex.h"
#include "Render/OpenGL/TextureCubemap.h"
#include "Render/OpenGL/Sampler.h"
#include "Tests/TestUtils.h"

namespace Eugenix::Scene
{
	class Skybox
	{
	public:
		[[nodiscard]] bool Create(const Assets::CubemapPaths& imagePaths)
		{
			if (!Tutorial::LoadCubemap(cubemap, imagePaths))
				return false;

			const std::array<Eugenix::Render::Vertex::Pos, 24> vertices
			{ {
				//Front
				{{ -1.0f, -1.0f, 1.0f }},
				{ { 1.0, -1.0, 1.0 } },
				{ { 1.0,  1.0, 1.0 } },
				{ { -1.0, 1.0, 1.0 } },
				//Left
				{ { -1.0, -1.0, 1.0 } },
				{ { -1.0, 1.0, 1.0 } },
				{ { -1.0, 1.0, -1.0 } },
				{ { -1.0, -1.0, -1.0 } },
				//Right
				{ { 1.0, -1.0, 1.0 } },
				{ { 1.0, -1.0, -1.0 } },
				{ { 1.0, 1.0, -1.0 } },
				{ { 1.0, 1.0, 1.0 } },
				//Top
				{ { -1.0, 1.0, 1.0 } },
				{ { 1.0, 1.0, 1.0 } },
				{ { 1.0, 1.0, -1.0 } },
				{ { -1.0, 1.0, -1.0 } },
				//Bottom
				{ { -1.0, -1.0, 1.0 } },
				{ { -1.0, -1.0, -1.0 } },
				{ { 1.0, -1.0, -1.0 } },
				{ { 1.0, -1.0, 1.0 } },
				//Back
				{ { -1.0, -1.0, -1.0 } },
				{ { -1.0, 1.0, -1.0 } },
				{ { 1.0, 1.0, -1.0 } },
				{ { 1.0, -1.0, -1.0 } },
			} };

			const std::array<uint32_t, 36> indices =
			{
				0, 2, 1, 3, 2, 0,
				4, 6, 5, 7, 6, 4,
				8, 10, 9, 11, 10, 8,
				12, 14, 13, 15, 14, 12,
				16, 18, 17, 19, 18, 16,
				20, 22, 21, 23, 22, 20
			};

			skyboxMesh.Build(std::span{ vertices }, std::span{ indices });

			pipeline = Eugenix::MakeProgramFromFiles("Shaders/simple_skybox.vert", "Shaders/simple_skybox.frag");
			pipeline.SetUniform("u_cubemap", 0);

			sampler.Create();
			sampler.Parameter(Eugenix::Render::TextureParam::MinFilter, Eugenix::Render::TextureFilter::Linear);
			sampler.Parameter(Eugenix::Render::TextureParam::MagFilter, Eugenix::Render::TextureFilter::Linear);
			sampler.Parameter(Eugenix::Render::TextureParam::WrapS, Eugenix::Render::TextureWrapping::ClampToEdge);
			sampler.Parameter(Eugenix::Render::TextureParam::WrapT, Eugenix::Render::TextureWrapping::ClampToEdge);
			sampler.Parameter(Eugenix::Render::TextureParam::WrapR, Eugenix::Render::TextureWrapping::ClampToEdge);
			return true;
		}

		void render(const glm::mat4& viewProjectionSkyboxMatrix)
		{
			cubemap.Bind();
			sampler.Bind(0);

			skyboxMesh.Bind();

			pipeline.Bind();
			pipeline.SetUniform("u_viewProjectionMatrix", viewProjectionSkyboxMatrix);

			Eugenix::Render::OpenGL::Commands::DepthMask(false);

			skyboxMesh.Draw();

			Eugenix::Render::OpenGL::Commands::DepthMask(true);
		}

	private:
		Eugenix::Render::Mesh skyboxMesh;
		Eugenix::Render::OpenGL::ShaderProgram pipeline;
		Eugenix::Render::OpenGL::TextureCubemap cubemap;
		Eugenix::Render::OpenGL::Sampler sampler;
	};
} // namespace Eugenix::Scene

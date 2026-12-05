#pragma once

#include <span>

#define GLM_FORCE_RADIANS
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "TestUtils.h"

// Sandbox headers
#include "App/SandboxApp.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/Commands.h"
#include "Render/Mesh.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/VertexArray.h"
#include "Render/Utils/MeshGenerator.h"

namespace Eugenix
{
	class UBOTestApp final : public SandboxApp
	{
	protected:
		bool onInit() override
		{
			_camera = Camera(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 2.0f, 0.1f);

			CreateGeometry();
			CreatePipelines();
			CreateUBOs();

			Render::OpenGL::Pipeline::Enable(Render::PipelineFeature::DepthTest);

			Render::OpenGL::Commands::Clear(0.2f, 0.0f, 0.2f);

			return true;
		}

		void onResize() override
		{
			if (width() > 0 && height() > 0)
					_cameraData.proj = glm::perspective(glm::radians(45.0f), float(width()) / float(height()), 0.1f, 100.0f);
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

			_cameraData.view = _camera.CalculateViewMatrix();
			_cameraUBO.Update(Core::MakeData(&_cameraData));
			//_cameraUBO.Update(Core::MakeData(&_cameraData.view), sizeof(glm::mat4));

			_program.Bind();
			{
				_modelMat = glm::mat4(1.0f);

				_modelMat = glm::mat4(1.0f);
				_modelMat = glm::translate(_modelMat, glm::vec3(-1.0f, 0.0f, -3.0f));
				_modelMat = glm::rotate(_modelMat, 0.0f, glm::vec3(1.0f, 0.0f, 0.0f));
				_modelMat = glm::rotate(_modelMat, 0.0f, glm::vec3(0.0f, 1.0f, 0.0f));
				_modelMat = glm::rotate(_modelMat, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f));
				_modelMat = glm::scale(_modelMat, glm::vec3(0.5f, 0.5f, 0.75f));
				_materialData.color = glm::vec4{ 0.0f, 1.0f, 1.0f, 1.0f };

				_materialUBO.Update(Core::MakeData(&_materialData));
				_transformUBO.Update(Core::MakeData(&_modelMat));

				_meshes[0].Bind();
				_meshes[0].Draw();

				_modelMat = glm::mat4(1.0f);
				_modelMat = glm::translate(_modelMat, glm::vec3(1.0f, 0.0f, -3.0f));
				_modelMat = glm::rotate(_modelMat, 0.0f, glm::vec3(1.0f, 0.0f, 0.0f));
				_modelMat = glm::rotate(_modelMat, 0.0f, glm::vec3(0.0f, 1.0f, 0.0f));
				_modelMat = glm::rotate(_modelMat, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f));
				_modelMat = glm::scale(_modelMat, glm::vec3(0.5f, 0.5f, 0.75f));
				_materialData.color = glm::vec4{ 1.0f, 1.0f, 0.0f, 1.0 };

				_materialUBO.Update(Core::MakeData(&_materialData));
				_transformUBO.Update(Core::MakeData(&_modelMat));
				_meshes[1].Bind();
				_meshes[1].Draw();

				_modelMat = glm::mat4(1.0f);
				_modelMat = glm::translate(_modelMat, glm::vec3(0.0f, 0.0f, -3.0f));
				_modelMat = glm::rotate(_modelMat, 0.0f, glm::vec3(1.0f, 0.0f, 0.0f));
				_modelMat = glm::rotate(_modelMat, 0.0f, glm::vec3(0.0f, 1.0f, 0.0f));
				_modelMat = glm::rotate(_modelMat, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f));
				_modelMat = glm::scale(_modelMat, glm::vec3(0.5f, 0.5f, 0.75f));
				_materialData.color = glm::vec4(1.0f);

				_materialUBO.Update(Core::MakeData(&_materialData));
				_transformUBO.Update(Core::MakeData(&_modelMat));
				_mesh.Bind();
				_mesh.Draw();
			}
		}

	private:
		void CreateGeometry()
		{
			const std::array<Eugenix::Render::Vertex::Pos, 4> verts =
			{ {
				{{-1.0f, -1.0f, 0.0f }},
				{{ 0.0f, -1.0f, 1.0f }},
				{{ 1.0f, -1.0f, 0.0f }},
				{{ 0.0f,  1.0f, 0.0f }}
			} };

			const std::array<uint32_t, 12> inds
			{
				0, 3, 1,
				1, 3, 2,
				2, 3, 0,
				0, 1, 2,
			};

			_mesh.Build(std::span{ verts }, std::span{ inds });

			Render::Mesh mesh{};
			mesh.Build(std::span{ verts }, std::span{ inds });

			_meshes.push_back(mesh);

			auto genMesh = Render::Utils::CreateCube();
			_meshes.push_back(genMesh);
		}

		void CreatePipelines()
		{
			_program = MakeProgramFromFiles("Shaders/simple_pos_transform_ubo.vert", "Shaders/simple_pos_transform_ubo.frag");
		}

		void CreateUBOs()
		{
			_cameraData.view = _camera.CalculateViewMatrix();
			_cameraData.proj = glm::perspective(glm::radians(45.0f), (GLfloat)width() / (GLfloat)height(), 0.1f, 100.0f);

			_transformUBO.Create();
			_transformUBO.Storage(Core::MakeData(&_modelMat), GL_DYNAMIC_STORAGE_BIT);
			//glBindBufferBase(GL_UNIFORM_BUFFER, (GLuint)Render::BufferBinding::Transform, _transformUBO.NativeHandle());
			_transformUBO.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Transform);

			_cameraUBO.Create();
			_cameraUBO.Storage(Core::MakeData(&_cameraData), GL_DYNAMIC_STORAGE_BIT);
			//glBindBufferBase(GL_UNIFORM_BUFFER, (GLuint)Render::BufferBinding::Camera, _cameraUBO.NativeHandle());
			_cameraUBO.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Camera);

			_materialUBO.Create();
			_materialUBO.Storage(Core::MakeData(&_materialData), GL_DYNAMIC_STORAGE_BIT);
			//glBindBufferBase(GL_UNIFORM_BUFFER, (GLuint)Render::BufferBinding::Material, _materialUBO.NativeHandle());
			_materialUBO.Bind(Render::BufferTarget::UBO, Render::BufferBinding::Material);
		}

		Eugenix::Camera _camera{};

		std::vector<Render::Mesh> _meshes;
		Render::Mesh _mesh;

		Eugenix::Render::OpenGL::ShaderProgram _program{};

		UBO::Camera _cameraData{};
		UBO::Material _materialData{};
		glm::mat4 _modelMat;

		Render::OpenGL::Buffer _transformUBO{};
		Render::OpenGL::Buffer _cameraUBO{};
		Render::OpenGL::Buffer _materialUBO{};
	};
}

#pragma once

#include "App/SandboxApp.h"
#include "Assets/AssimpModelLoader.h"
#include "Core/Log.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Render/OpenGL/Texture2D.h"
#include "Render/OpenGL/VertexArray.h"
#include "Render/Vertex.h"

namespace
{
	struct Texture
	{
		Eugenix::Render::OpenGL::Texture2D texture;
		std::string type;
		aiString path;  // храним путь к текстуре для нужд сравнения объектов текстур
	};

	struct Mesh
	{
		std::vector<Eugenix::Render::Vertex::PosNormalUV> vertices;
		std::vector<uint32_t> indices;
		int materialIndex;
	};

	std::string directory;
	std::vector<Mesh> meshes;
	std::vector<Texture> textures;

	class AssimpLoader
	{
	public:
		void Load(std::string_view path)
		{
			for (auto& texture : textures) texture.texture.Destroy();
			textures.clear();
			meshes.clear();
			const auto* scene = _modelLoader.Load(std::string(path));
			if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode)
			{
				return;
			}

			directory = path.substr(0, path.find_last_of('/'));

			processNode(scene->mRootNode, scene);
		}
	private:
		void processNode(aiNode* node, const aiScene* scene)
		{
			for (unsigned int i = 0; i < node->mNumMeshes; i++)
			{
				aiMesh* mesh = scene->mMeshes[node->mMeshes[i]];
				meshes.push_back(processMesh(mesh, scene));
			}
			for (unsigned int i = 0; i < node->mNumChildren; i++)
			{
				processNode(node->mChildren[i], scene);
			}
		}

		Mesh processMesh(aiMesh* mesh, const aiScene* scene)
		{
			Mesh m{};

			Eugenix::LogInfo("processMesh: {}. MatIndex - {}", mesh->mName.C_Str(), mesh->mMaterialIndex);

			for (uint32_t i = 0; i < mesh->mNumVertices; i++)
			{
				Eugenix::Render::Vertex::PosNormalUV vertex;

				vertex.pos = { mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z };
				if (mesh->mNormals)
					vertex.normal = { mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z };
				else
					vertex.normal = { 0.0f, 0.0f, 0.0f };
				if (mesh->mTextureCoords[0])
					vertex.uv = { mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y };
				else
					vertex.uv = { 0.0f, 0.0f };

;				m.vertices.push_back(vertex);
			}

			for (uint32_t i = 0; i < mesh->mNumFaces; i++)
			{
				aiFace face = mesh->mFaces[i];
				for (uint32_t j = 0; j < face.mNumIndices; j++)
					m.indices.push_back(face.mIndices[j]);
			}

			Eugenix::LogInfo("Materials count: {}", scene->mNumMaterials);
			for (int i = 0; i < scene->mNumMaterials; i++)
			{
				Eugenix::LogInfo("Material {} - {}", i, scene->mMaterials[i]->GetName().C_Str());
			}

			if (mesh->mMaterialIndex >= 0)
			{
				aiMaterial* material = scene->mMaterials[mesh->mMaterialIndex];

				Eugenix::LogInfo("Mesh has diffuse: {}, normals: {} specular: {}", 
					material->GetTextureCount(aiTextureType_DIFFUSE), material->GetTextureCount(aiTextureType_NORMALS), material->GetTextureCount(aiTextureType_SPECULAR));

				std::vector<Texture> diffuseMaps = loadMaterialTextures(material,
					aiTextureType_DIFFUSE, "texture_diffuse");
				textures.insert(textures.end(), diffuseMaps.begin(), diffuseMaps.end());
				std::vector<Texture> normalMaps = loadMaterialTextures(material,
					aiTextureType_NORMALS, "texture_normal");
				textures.insert(textures.end(), normalMaps.begin(), normalMaps.end());
				std::vector<Texture> specularMaps = loadMaterialTextures(material,
					aiTextureType_SPECULAR, "texture_specular");
				textures.insert(textures.end(), specularMaps.begin(), specularMaps.end());
			}

			m.materialIndex = mesh->mMaterialIndex;

			Eugenix::LogInfo("\n");

			return m;
		}

		std::vector<Texture> loadMaterialTextures(aiMaterial* mat, aiTextureType type, std::string typeName)
		{
			Eugenix::Assets::ImageLoader imageLoader{};

			std::vector<Texture> textures;
			for (unsigned int i = 0; i < mat->GetTextureCount(type); i++)
			{
				aiString str;
				mat->GetTexture(type, i, &str);
				Texture texture;

				const std::filesystem::path base = directory;
				const std::filesystem::path texPath = base / str.C_Str();
				Eugenix::LogInfo("load texture: {}", texPath.string());

				// TODO
				//for (unsigned int j = 0; j < .size(); j++)
				//{
				//	if (std::strcmp(textures_loaded[j].path.C_Str(), str.C_Str()) == 0)
				//	{
				//		textures.push_back(textures_loaded[j]);
				//		break;
				//	}
				//}

				const auto image = imageLoader.Load(texPath.string());

				//!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
				// TODO check with typeName!!!!!!!!!!!!!!!!!!!
				// For colorSpace check

				texture.texture.Create();
				texture.texture.Upload(image);

				//texture.id = TextureFromFile(str.C_Str(), directory);
				texture.type = typeName;
				//texture.path = str;
				textures.push_back(texture);
			}
			return textures;
		}

		Eugenix::Assets::AssimpModelLoader _modelLoader{};
	};
}

namespace Eugenix
{
	class AssimpLoaderApp final : public SandboxApp
	{
	protected:
		bool onInit() override
		{
			_loader.Load("Models/nanosuit/nanosuit.obj");



			return true;
		}

		void onCleanup() override
		{
			for (auto& texture : textures) texture.texture.Destroy();
			textures.clear();
			meshes.clear();
		}
	private:
		AssimpLoader _loader{};
	};
} // namespace Eugenix

#pragma once

#include <sstream>
#include <string>
#include <string_view>

#include <json11/json11.hpp>

#include "Core/Log.h"

#include "Assets/ObjModelLoader.h"
#include "Render/Mesh.h"
#include "Render/Model.h"

#include "Scene/Light.h"
#include "Scene/Skybox.h"

using namespace json11;

namespace
{
	Eugenix::Assets::ObjModelLoader _modelLoader{};

	struct Material2
	{
		std::string shaderName;

		glm::vec3 ambient;
		glm::vec3 diffuse;
		glm::vec3 specular;
		float shininess;

		enum MapTypes 
		{
			DIFFUSE_MAP,
			NORMAL_MAP,
			SPECULAR_MAP,
			HEIGHT_MAP,
			EMISSION_MAP,
			REFLECTION_MAP,
			ENV_MAP,
			MAX_MAPS
		};

		std::vector<Eugenix::Assets::ImageData*> map = { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
		std::vector<uint32_t> tex = { 0, 0, 0, 0, 0, 0, 0 };
	};

	class SceneModel
	{
	public:
		glm::vec3 position;
		glm::quat rotation;
		glm::vec3 scale;

		Eugenix::Render::Mesh geometry;
		std::vector<Material2*> materials{ new Material2() };

		Eugenix::Render::Model model;
		bool isModel = false;
	};

	class Scene2
	{
	public:

		void AddModel(const SceneModel& model)
		{
			m_models.push_back(model);
		}

		void AddLight(const Eugenix::Scene::Light& light)
		{
			m_lights.push_back(light);
		}

		glm::vec3 ambientLight;

		std::map<std::string, json11::Json> m_prefabs;
		std::vector<SceneModel> m_models;
		std::vector<Eugenix::Scene::Light> m_lights;

		Eugenix::Scene::Skybox skybox;
	};

	Json assign(Json lhs, const Json& rhs) 
	{
		assert(rhs.is_object());

		Json::object object;
		if (lhs.is_object())
			object = lhs.object_items();

		for (auto& item : rhs.object_items()) 
		{
			if (item.second.is_object())
				object[item.first] = assign(lhs[item.first], item.second);
			else 
				object[item.first] = item.second;
		}
		return Json(object);
	}

	inline glm::vec3 toVec3(const Json& arr) 
	{
		assert(arr.is_array());
		return glm::vec3(arr[0].number_value(), arr[1].number_value(), arr[2].number_value());
	}
	inline glm::vec3 colorToVec3(const Json& color) 
	{
		if (color.is_number()) return glm::vec3(color.number_value());
		return toVec3(color);
	}

	inline void setColor(glm::vec3& dst, const Json& src) 
	{
		if (!src.is_null())
			dst = colorToVec3(src);
	}

	class SceneLoader
	{
	private:

		Material2* parseMaterial(Material2* material, const Json& def)
		{
			assert(def.is_object());
			if (def["shaderName"].is_string())
				material->shaderName = def["shaderName"].string_value();

			setColor(material->ambient, def["ambient"]);
			setColor(material->diffuse, def["diffuse"]);
			setColor(material->specular, def["specular"]);

			if (!def["shininess"].is_null())
				material->shininess = def["shininess"].number_value();

			if (!def["diffuseMap"].is_null()) {
				material->map[Material2::DIFFUSE_MAP] = {}; // load by def["diffuseMap"].string_value()
				//material->map[Material2::DIFFUSE_MAP]->sRGB = true;
			}
			if (!def["specularMap"].is_null()) {
				material->map[Material2::SPECULAR_MAP] = {}; // load by def["specularMap"].string_value()
				//material->map[Material2::SPECULAR_MAP]->sRGB = true;
			}
			if (!def["emissionMap"].is_null()) {
				material->map[Material2::EMISSION_MAP] = {}; // load by def["emissionMap"].string_value()
				//material->map[Material2::EMISSION_MAP]->sRGB = true;
			}
			if (!def["normalMap"].is_null())
				material->map[Material2::NORMAL_MAP] = {}; // load by def["normalMap"].string_value()

			return material;
		}

		void parseModel(SceneModel& model, const Json& def) 
		{
			// Parse geometry
			if (!def["geometry"].is_null()) 
			{
				const Json& defGeom = def["geometry"];
				// todo : get from loader (path - defGeom.string_value()) or by type for MeshGenerator

				if (defGeom.string_value() == "Models/plane.obj")
				{
					model.model = _modelLoader.Load(defGeom.string_value().c_str());
					model.isModel = true;
				}
				else
				{
					model.geometry = Eugenix::Render::Utils::CreateCube();
				}
				
			}

			// Parse material
			const Json& materialDef = def["material"];
			if (materialDef.is_object()) 
			{
				assert(model.materials.size() <= 1);
				if (model.materials.empty())
					model.materials.push_back(new Material2());
				parseMaterial(model.materials.back(), materialDef);
			}
			else if (materialDef.is_array())
			{
				if (model.materials.empty()) 
				{
					for (auto& matDef : materialDef.array_items())
						model.materials.push_back(parseMaterial(new Material2(), matDef));
				}
				else {
					assert(model.materials.size() == materialDef.array_items().size());
					for (size_t i = 0; i < materialDef.array_items().size(); ++i)
						parseMaterial(model.materials[i], materialDef[i]);
				}
			}

			// Parse transform
			if (!def["position"].is_null()) 
			{
				model.position = toVec3(def["position"]);
			}
			if (!def["rotation"].is_null()) 
			{
				model.rotation = glm::quat(toVec3(def["rotation"]));
			}
			if (!def["scale"].is_null()) 
			{
				const Json& scaleDef = def["scale"];
				model.scale = scaleDef.is_number() ? glm::vec3(scaleDef.number_value()) : toVec3(scaleDef);
			}
		}

	public:
		Scene2 Load(std::string_view path)
		{
			Scene2 scene{};

			std::string err;
			auto sceneData = Eugenix::IO::File::ReadText(path);
			const char* rawData = sceneData.data();

			json11::Json jsonScene = json11::Json::parse(rawData, err);
			if (!err.empty())
			{			
				Eugenix::LogError("Scene ({}) parse error: {}", path, err);
			}

			// TODO : separate prefabs into its own file
			// Parse prefabs
			if (jsonScene.is_object() && jsonScene["prefabs"].is_object()) 
			{
				const json11::Json::object& prefabs = jsonScene["prefabs"].object_items();
				for (auto& it : prefabs)
					scene.m_prefabs[it.first] = it.second;
			}

			auto t = jsonScene["skybox"].is_array();

			std::array<std::string_view, 6> skyboxImages;

			if (jsonScene["skybox"].is_string())
			{
				const std::string& skyboxPath = jsonScene["skybox"].string_value();
			//	if (skyboxPath.back() == '/' || skyboxPath.back() == '\\') {
			//		skybox[0] = resources.getImage(skyboxPath + "px.jpg");
			//		skybox[1] = resources.getImage(skyboxPath + "nx.jpg");
			//		skybox[2] = resources.getImage(skyboxPath + "py.jpg");
			//		skybox[3] = resources.getImage(skyboxPath + "ny.jpg");
			//		skybox[4] = resources.getImage(skyboxPath + "pz.jpg");
			//		skybox[5] = resources.getImage(skyboxPath + "nz.jpg");
			//	}
			//	else {
			//		for (int i = 0; i < 6; i++)
			//			skybox[i] = resources.getImage(skyboxPath);
			//	}
			}
			else if (jsonScene["skybox"].is_array()) {
				for (int i = 0; i < 6; i++)
					skyboxImages[i] = jsonScene["skybox"][i].string_value();
			}
			//for (int i = 0; i < 6; i++)
			//	if (skybox[i])
			//		skybox[i]->sRGB = true;

			if (!skyboxImages[0].empty())
			{
				scene.skybox.Create(skyboxImages);
			}

			const json11::Json::array& objects = jsonScene["objects"].array_items();
			for (size_t i = 0; i < objects.size(); ++i) 
			{
				Json def = objects[i];
				assert(def.is_object());

				if (def["prefab"].is_string()) 
				{
					auto prefabIter = scene.m_prefabs.find(def["prefab"].string_value());
					if (prefabIter != scene.m_prefabs.end())
					{
						def = assign(prefabIter->second, def);
					}
					else 
					{
						Eugenix::LogWarn("Could not find prefab \"{}\"", def["prefab"].string_value().c_str());
					}
				}

				// Parse light
				const Json& lightDef = def["light"];
				if (!lightDef.is_null()) 
				{
					scene.m_lights.emplace_back();
					Eugenix::Scene::Light& light = scene.m_lights.back();
					const std::string& lightType = lightDef["type"].string_value();
					if (lightType == "ambient") light.type = Eugenix::Scene::LightType::Ambient;
					else if (lightType == "directional") light.type = Eugenix::Scene::LightType::Directional;
					else if (lightType == "point") light.type = Eugenix::Scene::LightType::Point;
					else if (lightType == "spot") light.type = Eugenix::Scene::LightType::Spot;
					else Eugenix::LogError("Unknown light type \"{}\"", lightType.c_str());
					if (!lightDef["color"].is_null())
						light.color = colorToVec3(lightDef["color"]);
					if (!def["position"].is_null())
						light.position = toVec3(def["position"]);
					if (!lightDef["direction"].is_null())
						light.direction = toVec3(lightDef["direction"]);
				}

				SceneModel* model = nullptr;

				if (!def["geometry"].is_null()) 
				{
					scene.m_models.emplace_back();
					model = &scene.m_models.back();
				}

				if (model)
				{
					parseModel(*model, def);
					scene.AddModel(*model);
				}
			}

			return scene;
		}
	};
}

namespace Eugenix
{
	class SceneSystemApp final : public SandboxApp
	{
	protected:
		bool onInit() override
		{
			Render::OpenGL::Pipeline::Enable(Render::PipelineFeature::DepthTest);

			Render::OpenGL::Commands::Clear(0.2f, 0.0f, 0.2f);

			_scene = _sceneLoader.Load("Scenes/TestScene.json");

			_program = MakeProgramFromFiles("Shaders/simple_pos_transform.vert", "Shaders/simple_pos_transform.frag");

			_camera = Camera(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 2.0f, 0.1f);

			return true;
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

			Render::OpenGL::Commands::DepthMask(true);

			glm::mat4 projection = glm::perspective(45.0f, (GLfloat)width() / (GLfloat)height(), 0.1f, 100.0f);

			glm::mat4 view = glm::mat4(glm::mat3(_camera.CalculateViewMatrix()));
			_scene.skybox.render(projection * view);

			_program.Bind();
			_program.SetUniform("view", _camera.CalculateViewMatrix());
			_program.SetUniform("projection", projection);

			for (auto& sceneModel : _scene.m_models)
			{
				glm::mat4 model = glm::mat4(1.0f);

				model = glm::mat4(1.0f);
				model = glm::translate(model, sceneModel.position);
				// TODO : rotate & scale
				model = glm::rotate(model, 0.0f, glm::vec3(1.0f, 0.0f, 0.0f));
				model = glm::rotate(model, 0.0f, glm::vec3(0.0f, 1.0f, 0.0f));
				model = glm::rotate(model, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f));
				model = glm::scale(model, glm::vec3(0.5f, 0.5f, 0.75f));
				_program.SetUniform("model", model);

				if (sceneModel.isModel)
				{
					sceneModel.model.Render();
				}
				else
				{
					sceneModel.geometry.Bind();
					sceneModel.geometry.Draw();
				}

			}
		}

	private:
		SceneLoader _sceneLoader{};
		

		Scene2 _scene{};
		Eugenix::Camera _camera{};
		Eugenix::Render::OpenGL::ShaderProgram _program{};
	};
}

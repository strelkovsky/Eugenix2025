#pragma once

#include <fstream>
#include <string>
#include <vector>

#include "App/SandboxApp.h"

namespace
{
	static bool fileExists(const std::string& path)
	{
		std::ifstream f(path);
		return f.good();
	}

	static std::string getCanonicalDir(const std::string& path)
	{
		// TODO: Not portable
		return path.back() == '/' ? path : (path + "/");
	}
}

namespace Eugenix
{
	enum CachePolicy 
	{
		NO_CACHE,
		USE_CACHE
	};

	// TODO : merge with ResourceCache Nathan
	class Resources
	{
	public:
		void addPath(const std::string& path)
		{
			m_paths.insert(m_paths.begin(), getCanonicalDir(path));
		}
		void removePath(const std::string& path)
		{
			m_paths.erase(std::find(m_paths.begin(), m_paths.end(), getCanonicalDir(path)));
		}
		std::string findPath(const std::string& path) const
		{
			for (auto& it : m_paths) {
				std::string fullPath = it + path;
				if (fileExists(fullPath))
					return fullPath;
			}
			//logError("Could not find file \"%s\" from any of the resource paths", path.c_str());
			//ASSERT(0);
			return "";
		}

	private:
	private:
		std::vector<std::string> m_paths;
	};

	class ResourcesTest : public SandboxApp
	{
	protected:
		bool onInit() override
		{
			_resources.addPath("./");
			_resources.addPath("TestPath");

			auto testPathFor = _resources.findPath("where_is_this_resource.test");

			return true;
		}

	private:
		Resources _resources{};
	};
}

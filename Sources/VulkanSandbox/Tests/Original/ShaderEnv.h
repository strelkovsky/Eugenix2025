#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Json.h"
#include "Geometry.h"

namespace Eugenix::Vulkan::Tutorial::Original
{
    class ShaderEnvApp final : public RasterLesson
    {
      public:
        ShaderEnvApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        json11::Json config;
        std::map<std::string, Pass<vec4>> programs;
        IndexedMesh square;
        std::string selected;
        bool prepared{};

        Status prepareSample() override
        {
            encodedOutput = true;
            clearColor(.2f, .3f, .3f, 1);
            EX_ASSIGN(config, readConfig(fs::path(TUTORIAL_SPV) / "ShaderEnv.json"));
            const auto data = rectangle(.5f, .5f);
            EX_TRY(square.init(upload(data.vertices), upload(data.indices)));
            for (const auto& [name, desc] : config.object_items())
            {
                if (name.empty() || !desc["shaders"]["vert"].is_string() ||
                    !desc["shaders"]["frag"].is_string())
                    return fail(ErrorKind::Asset, "Invalid ShaderEnv program: " + name);
                auto& shader = programs[name].program;
                shader.vertex = "env_" + name + ".vert";
                shader.fragment = "env_" + name + ".frag";
                shader.vertexLayout = square.mesh.layout;
                shader.clockwise = true;
            }
            if (programs.empty())
                return fail(ErrorKind::Asset, "Empty ShaderEnv manifest");
            selected = programs.begin()->first;
            return {};
        }

        Status drawGui() override
        {
            ImGui::SetNextWindowSize(ImVec2(310, 150), ImGuiCond_FirstUseEver);
            ImGui::Begin("ShaderEnv");
            if (ImGui::BeginCombo("Program", selected.c_str()))
            {
                for (const auto& [name, desc] : config.object_items())
                    if (ImGui::Selectable(name.c_str(), selected == name))
                        selected = name;
                ImGui::EndCombo();
            }
            const auto& info = config[selected];
            for (const auto& [stage, file] : info["shaders"].object_items())
                ImGui::Text("%s: %s", stage.c_str(), file.string_value().c_str());
            for (const auto& define : info["defines"].array_items())
                ImGui::Text("#define %s", define.string_value().c_str());
            ImGui::End();
            return {};
        }

        Status drawSample() override
        {
            EX_TRY(start(false));
            // Validate every configured program against the active render target on the first frame.
            if (!prepared)
            {
                for (const auto& [name, pass] : programs)
                    EX_TRY(graphics(pass.program));
                prepared = true;
            }
            use(programs.find(selected)->second);
            select(square.mesh);
            EX_TRY(indexed(square.count));
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original

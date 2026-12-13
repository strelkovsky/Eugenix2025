#pragma once

#include "../Tutorials/RasterLesson.h"
#include <fstream>

namespace Eugenix::Vulkan::Tutorial::Original
{
    class SpidexEngineApp final : public RasterLesson
    {
      public:
        SpidexEngineApp(const char* title, int frames) : RasterLesson(title, frames)
        {
            _config.window = {title, 1920, 1080};
        }

      private:
        struct Settings
        {
            vec3 background{};
            float value{};
        };
        Settings current, saved;
        bool showConsole = true, showProperties = true, showHelp{};
        Mesh triangle;
        Pass<vec4> program{{"simple_pos.vert", "simple_pos.frag"}};

        Result<> prepareSample() override
        {
            encodedOutput = true;
            const std::vector<vec3> points{{-.5f, -.5f, 0}, {.5f, -.5f, 0}, {0, .5f, 0}};
            Buffer* buffer{};
            EX_ASSIGN(buffer, upload(points));
            EX_TRY(triangle.vertices(0, buffer, sizeof(vec3)));
            triangle.attribute(0, 3, 0);
            ImageData logo;
            EX_ASSIGN(logo, loadRgba("Textures/logo.png"));
            GLFWimage icon{int(logo.extent.width), int(logo.extent.height), logo.pixels.get()};
            glfwSetWindowIcon(_window.GetGLFWWindow(), 1, &icon);
            if (std::ifstream("Fonts/comic.ttf").good())
                ImGui::GetIO().Fonts->AddFontFromFileTTF("Fonts/comic.ttf", 16.f);
            return {};
        }

        void menu()
        {
            if (!ImGui::BeginMainMenuBar())
                return;
            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("Create scene"))
                    current = {};
                if (ImGui::MenuItem("Open scene"))
                    current = saved;
                if (ImGui::MenuItem("Save scene"))
                    saved = current;
                ImGui::Separator();
                if (ImGui::MenuItem("Exit"))
                    glfwSetWindowShouldClose(_window.GetGLFWWindow(), GLFW_TRUE);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Edit"))
            {
                if (ImGui::MenuItem("Reset color"))
                    current.background = vec3(0);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("View"))
            {
                ImGui::MenuItem("Spidex", nullptr, &showProperties);
                ImGui::MenuItem("Output Console", nullptr, &showConsole);
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Help"))
            {
                ImGui::MenuItem("About", nullptr, &showHelp);
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }

        Result<> drawGui() override
        {
            menu();
            if (showProperties)
            {
                ImGui::SetNextWindowSize({340, 175}, ImGuiCond_FirstUseEver);
                ImGui::Begin("Spidex", &showProperties);
                ImGui::TextUnformatted("Spidex Engine 3d");
                if (ImGui::Button("Save"))
                    saved = current;
                ImGui::SameLine();
                ImGui::TextUnformatted("Current session only");
                ImGui::SliderFloat("float", &current.value, 0, 1);
                ImGui::ColorEdit3("Color", glm::value_ptr(current.background));
                ImGui::End();
            }
            if (showConsole)
            {
                const auto& io = ImGui::GetIO();
                const float size = std::min(200.f, io.DisplaySize.y * .3f);
                ImGui::SetNextWindowPos({0, io.DisplaySize.y - size - 25});
                ImGui::SetNextWindowSize({io.DisplaySize.x, size});
                ImGui::Begin("Output Console", nullptr,
                             ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoCollapse);
                ImGui::Text("Mouse pos X %.3f Mouse pos Y %.3f", io.MousePos.x, io.MousePos.y);
                ImGui::End();
            }
            if (showHelp)
            {
                ImGui::Begin("About", &showHelp, ImGuiWindowFlags_AlwaysAutoResize);
                ImGui::TextUnformatted("Spidex Engine 3d / VulkanSandbox");
                ImGui::TextUnformatted("File > Open scene restores the last settings saved in this session.");
                ImGui::End();
            }
            clearColor(current.background.r, current.background.g, current.background.b, 1);
            return {};
        }

        Result<> drawSample() override
        {
            start(false);
            use(program);
            select(triangle);
            EX_TRY(vertices(3));
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original

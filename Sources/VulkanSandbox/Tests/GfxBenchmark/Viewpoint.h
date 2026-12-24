#pragma once

#include "SandboxCommon/Camera/CameraInput.h"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // Navigation is only enabled in preview. A benchmark uses a frozen copy of this pose.
    struct Viewpoint
    {
        Eugenix::Scene::Camera camera;
        Eugenix::Scene::FirstPersonController controller{.speed = 3.f, .boost = 10.f / 3.f};
        bool active{};
        const char* status{};

        static Eugenix::Scene::Camera lookAt(vec3 eye, vec3 focus)
        {
            const vec3 direction = focus - eye;
            const float yaw = std::atan2(direction.z, direction.x);
            const float pitch = std::atan2(direction.y, std::hypot(direction.x, direction.z));
            return Eugenix::Scene::Camera(eye, degrees(yaw), degrees(pitch));
        }

        void toggle(vec3 eye, vec3 focus)
        {
            if (!active)
                camera = lookAt(eye, focus);
            active = !active;
            report(active ? "free" : "tour");
        }

        void move(const bool* keys, float dt, float dx, float dy)
        {
            if (dx || dy)
                controller.Rotate(camera, dx, dy);
            auto input = Sandbox::ReadWASD(keys);
            input.up = float(keys[GLFW_KEY_E]) - float(keys[GLFW_KEY_Q]);
            controller.Move(camera, input, dt, keys[GLFW_KEY_LEFT_SHIFT] || keys[GLFW_KEY_RIGHT_SHIFT]);
        }

        void save()
        {
            if (!valid(camera.Position(), camera.Yaw(), camera.Pitch()))
                return report("view outside supported range");
            const auto path = bookmark();
            std::error_code ec;
            fs::create_directories(path.parent_path(), ec);
            if (ec)
                return report("save failed");

            auto temp = path;
            temp += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
            std::ofstream out(temp);
            if (!out)
                return report("save failed");
            const auto p = camera.Position();
            out.imbue(std::locale::classic());
            out << "BistroCamera 1\n" << std::setprecision(std::numeric_limits<float>::max_digits10)
                << p.x << ' ' << p.y << ' ' << p.z << ' ' << camera.Yaw() << ' ' << camera.Pitch() << '\n';
            out.close();
            if (out)
            {
                fs::rename(temp, path, ec);
                if (!ec)
                    return report("saved");
            }
            fs::remove(temp, ec);
            report("save failed");
        }

        bool load()
        {
            std::ifstream in(bookmark());
            in.imbue(std::locale::classic());
            std::string tag;
            int version{};
            vec3 p{};
            float yaw{}, pitch{};
            // Bound positions to retain enough precision for the view basis in this scene.
            if (!(in >> tag >> version >> p.x >> p.y >> p.z >> yaw >> pitch) ||
                tag != "BistroCamera" || version != 1 || !(in >> std::ws).eof() ||
                !valid(p, yaw, pitch))
            {
                report("missing or invalid bookmark");
                return false;
            }
            camera = Eugenix::Scene::Camera(p, yaw, pitch);
            active = true;
            report("loaded");
            return true;
        }

      private:
        bool valid(vec3 p, float yaw, float pitch) const
        {
            return glm::all(glm::lessThanEqual(glm::abs(p), vec3(10000.f))) &&
                   std::isfinite(yaw) && std::isfinite(pitch) && std::abs(pitch) <= controller.pitchLimit;
        }

        static fs::path bookmark()
        {
            const auto folder = environment("EUGENIX_BISTRO_CAMERA_DIR");
            const auto root = folder.empty() ? (fs::path(SANDBOX_ASSETS) / "../../Build/BistroCamera").lexically_normal()
                                             : fs::path(folder);
            return root / "bistro.camera";
        }

        void report(const char* message)
        {
            status = message;
            std::printf("Bistro camera preview | %s\n", message);
            std::fflush(stdout);
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro

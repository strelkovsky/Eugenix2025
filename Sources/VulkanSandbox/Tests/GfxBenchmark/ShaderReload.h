#pragma once

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace Eugenix::Vulkan::Tutorial::Bistro
{
    // One compiler process per request. It can only write the candidate snapshot.
    // The render thread owns every Vulkan object and commits between submissions.
    class ShaderReload
    {
        fs::path scripts, source, workspace, candidate;
        HANDLE worker{};
        unsigned generation{};
        bool requested{}, dirty{};
        double nextScan{};
        std::map<fs::path, fs::file_time_type> timestamps;

        void report(std::string text, bool error = false)
        {
            failed = error;
            status = std::move(text);
            std::printf("Bistro shader reload | %s\n", status.c_str());
            std::fflush(stdout);
        }

        void scan(double now)
        {
            if (!watch || now < nextScan)
                return;
            nextScan = now + .4;
            std::error_code ec;
            std::map<fs::path, fs::file_time_type> files;
            for (fs::directory_iterator it(source, ec), end; !ec && it != end; it.increment(ec))
            {
                const auto& path = it->path();
                if (path.filename().native().starts_with(L"Bistro"))
                {
                    files.emplace(path, it->last_write_time(ec));
                    if (ec)
                        break;
                }
            }
            if (ec)
            {
                watch = false;
                report("watch failed: " + ec.message(), true);
                return;
            }
            // Require one quiet scan after a save, including atomic file replacement.
            if (files != timestamps)
            {
                timestamps = std::move(files);
                dirty = true;
            }
            else if (dirty)
            {
                dirty = false;
                requested = true;
            }
        }

        void launch(const fs::path& active)
        {
            requested = false;
            std::error_code ec;
            if (workspace.empty())
            {
                auto base = fs::temp_directory_path(ec);
                auto dir = base / ("BistroShaders-" + std::to_string(GetCurrentProcessId()) + "-" +
                                   std::to_string(GetTickCount64()));
                if (ec || !fs::create_directory(dir, ec))
                    return report("temporary directory unavailable: " + ec.message(), true);
                workspace = std::move(dir);
            }
            candidate = workspace / std::to_string(++generation);
            if (!fs::create_directory(candidate, ec))
                return report("snapshot directory unavailable: " + ec.message(), true);
            const auto previous = active.empty() ? fs::path(TUTORIAL_SPV) : active;
            std::wstring command = L"python.exe -I -B";
            for (const auto& path : {scripts / "ReloadShaders.py", source / ".", previous, candidate})
                command += L" \"" + path.wstring() + L"\"";
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                                nullptr, nullptr, &startup, &process))
                return report("cannot start python.exe, check PATH", true);
            CloseHandle(process.hThread);
            worker = process.hProcess;
            report("compiling");
        }

      public:
        bool watch{}, failed{};
        std::string status;

        ShaderReload() = default;
        ShaderReload(const ShaderReload&) = delete;
        ShaderReload& operator=(const ShaderReload&) = delete;

        ~ShaderReload()
        {
            if (worker)
            {
                WaitForSingleObject(worker, INFINITE);
                CloseHandle(worker);
            }
            std::error_code ec;
            if (!workspace.empty())
                fs::remove_all(workspace, ec);
        }

        Result<> init()
        {
            const auto mode = environment("EUGENIX_BISTRO_HOT_RELOAD");
            if (!mode.empty() && mode != "on" && mode != "off")
                return fail(ErrorKind::Initialization, "EUGENIX_BISTRO_HOT_RELOAD must be on or off");
            watch = mode == "on";
            const auto root = fs::path(TUTORIAL_ASSETS).parent_path().parent_path() / "VulkanSandbox";
            scripts = root / "Tests/GfxBenchmark";
            const auto path = environment("EUGENIX_BISTRO_SHADER_DIR");
            source = path.empty() ? root / "Shaders/GfxBenchmark" : fs::path(path);
            return {};
        }

        void request()
        {
            dirty = false;
            requested = true;
        }

        Result<> update(double now, fs::path& active, auto apply)
        {
            scan(now);
            if (!worker)
            {
                if (requested)
                    launch(active);
                return {};
            }
            const auto state = WaitForSingleObject(worker, 0);
            if (state == WAIT_TIMEOUT)
                return {};
            if (state != WAIT_OBJECT_0)
                return fail(ErrorKind::InvalidState, "Cannot poll Bistro shader worker");

            DWORD code = 1;
            GetExitCodeProcess(worker, &code);
            CloseHandle(worker);
            worker = nullptr;
            std::error_code ec;
            std::ifstream list(candidate / "changed.txt");
            if (code || !list)
            {
                std::ifstream log(candidate / "error.txt");
                std::string message{std::istreambuf_iterator<char>(log), {}};
                if (message.empty())
                    message = "worker failed, check Python and ReloadShaders.py";
                report("failed, previous shaders kept | " + message.substr(0, 2048), true);
            }
            else
            {
                std::set<std::string> changed;
                for (std::string name; list >> name;)
                    changed.insert(name);
                list.close();
                auto result = apply(candidate, changed);
                if (result)
                {
                    if (active.parent_path() == workspace)
                        fs::remove_all(active, ec);
                    active = candidate;
                    report("applied " + std::to_string(changed.size()) + " stages | " +
                           std::to_string(*result) + (*result == 1 ? " pipeline" : " pipelines"));
                    return {};
                }
                if (result.error().result == VK_ERROR_DEVICE_LOST)
                    return std::unexpected(result.error());
                report("failed, previous shaders kept | " + result.error().message, true);
            }
            fs::remove_all(candidate, ec);
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Bistro

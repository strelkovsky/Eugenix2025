#pragma once

#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "Render/Vulkan/Environment.h"
#include "Render/Vulkan/Result.h"

namespace Eugenix::Vulkan
{
    namespace fs = std::filesystem;

    // One compiler process per request. It can only write the candidate snapshot.
    // The render thread owns every Vulkan object and commits between submissions.
    class ShaderReload
    {
        fs::path scripts, source, bistroSource, workspace, candidate, active;
        std::set<std::string> stages;
        std::set<fs::path> inputs, folders;
        HANDLE worker{};
        unsigned generation{};
        bool requested{}, dirty{};
        double nextScan{};
        std::map<fs::path, fs::file_time_type> timestamps;

        void report(std::string text, bool error = false)
        {
            panelVisible = true;
            failed = error;
            status = std::move(text);
            std::printf("%s shader reload | %s\n", bistro ? "Bistro" : "Sample", status.c_str());
            std::fflush(stdout);
        }

        void scan(double now)
        {
            if (!watch || now < nextScan)
                return;
            nextScan = now + .4;
            std::error_code ec;
            std::map<fs::path, fs::file_time_type> files;
            for (const auto& path : inputs)
            {
                files.emplace(path, fs::last_write_time(path, ec));
                // Keep watching a deleted stage so saving it again can recover.
                if (ec == std::errc::no_such_file_or_directory)
                    ec.clear();
                if (ec)
                    break;
            }
            // Shared includes can affect several live programs. The worker recompiles
            // the active set and compares binaries before any Vulkan object is replaced.
            for (const auto& folder : folders)
            {
                if (ec)
                    break;
                const bool env = folder.filename() == "ShaderEnv";
                for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
                {
                    const auto& path = it->path();
                    if (folder.filename() == "Shaders" && !it.depth() &&
                        (path.filename() == "Bin" || path.filename() == "Vulkan" || path.filename() == "GfxBenchmark"))
                        it.disable_recursion_pending();
                    if ((folder == bistroSource && path.filename().native().starts_with(L"Bistro")) ||
                        env || path.extension() == ".glsl")
                    {
                        files.emplace(path, it->last_write_time(ec));
                        if (ec)
                            break;
                    }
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

        void launch()
        {
            requested = false;
            std::error_code ec;
            if (workspace.empty())
            {
                auto base = fs::temp_directory_path(ec);
                auto dir = base / ("VulkanSandboxShaders-" + std::to_string(GetCurrentProcessId()) + "-" +
                                   std::to_string(GetTickCount64()));
                if (ec || !fs::create_directory(dir, ec))
                    return report("temporary directory unavailable: " + ec.message(), true);
                workspace = std::move(dir);
            }
            candidate = workspace / std::to_string(++generation);
            if (!fs::create_directory(candidate, ec))
                return report("snapshot directory unavailable: " + ec.message(), true);
            {
                std::ofstream list(candidate / "stages.txt");
                for (const auto& stage : stages)
                    list << stage << '\n';
                list.close();
                if (!list)
                    return report("cannot write shader list", true);
            }
            const fs::path binaries(TUTORIAL_SPV);
            const auto previous = active.empty() ? binaries : active;
            std::wstring command = L"python.exe -I -B";
            for (const auto& path : {scripts / "ReloadShaders.py", source / ".", previous, candidate,
                                     fs::path(SANDBOX_ASSETS), binaries})
                command += L" \"" + path.wstring() + L"\"";
            if (bistro)
                command += L" \"" + (bistroSource / ".").wstring() + L"\"";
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
        bool bistro{}, watch{}, failed{}, panelVisible{};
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
            auto mode = bistro ? environmentVariable(L"EUGENIX_BISTRO_HOT_RELOAD") : L"";
            if (mode.empty())
                mode = environmentVariable(L"EUGENIX_VK_HOT_RELOAD");
            if (!mode.empty() && mode != L"on" && mode != L"off")
                return fail(ErrorKind::Initialization, "Shader hot reload must be on or off");
            watch = mode == L"on";
            const auto root = fs::path(TUTORIAL_ASSETS).parent_path().parent_path() / "VulkanSandbox";
            scripts = root / "Tests";
            source = environmentVariable(L"EUGENIX_VK_SHADER_DIR");
            if (source.empty())
                source = fs::path(SANDBOX_ASSETS) / "Shaders/Vulkan";
            if (bistro)
            {
                bistroSource = environmentVariable(L"EUGENIX_BISTRO_SHADER_DIR");
                if (bistroSource.empty())
                    bistroSource = root / "Shaders/GfxBenchmark";
                folders.insert(bistroSource);
            }
            return {};
        }

        bool supported() const { return bistro || !stages.empty(); }
        const fs::path& directory() const { return active; }

        fs::path shaderPath(const std::string& stage, const fs::path& directory)
        {
            const bool legacy = stage.find('/') != std::string::npos;
            // Bistro.sources covers its generated variants. Shared stages such as
            // screen.vert still belong to the regular sample compiler.
            if (!(bistro && stage.starts_with("Bistro")) && stages.insert(stage).second)
            {
                const auto local = scripts.parent_path() / "Shaders";
                const auto assets = fs::path(SANDBOX_ASSETS);
                const auto tutorials = source / "Tutorials";
                if (stage.starts_with("env_"))
                    folders.insert(assets / "ShaderEnv");
                else if (stage.starts_with("VectorProduct"))
                    inputs.insert(local / "VectorProduct.comp");
                else if (stage.starts_with("ScenePBR") || stage.starts_with("SceneDeferred"))
                {
                    if (stage.ends_with(".vert"))
                        inputs.insert(local / "SceneInstances.vert");
                    else
                        inputs.insert(tutorials / (stage == "SceneDeferred.frag" ?
                                      "DeferredShading_geometryProgram.frag" : stage.substr(5)));
                }
                else
                {
                    auto folder = legacy ? source : tutorials;
                    if (stage.starts_with("DebugDraw."))
                        folder = local;
                    if (stage.starts_with("simple_pos") || stage.starts_with("texture_shader_ubo"))
                        folder = assets / "Shaders";
                    const auto file = folder / stage;
                    inputs.insert(file);
                    folders.insert(file.parent_path());
                }
            }
            const auto file = stage + ".spv";
            std::error_code ec;
            if (!directory.empty() && fs::is_regular_file(directory / file, ec))
                return directory / file;
            const auto base = legacy ? fs::path(SANDBOX_ASSETS) / "Shaders/Vulkan" : fs::path(TUTORIAL_SPV);
            return base / file;
        }

        void request()
        {
            dirty = false;
            requested = true;
        }

        Result<> update(double now, auto apply)
        {
            scan(now);
            if (!worker)
            {
                if (requested)
                    launch();
                return {};
            }
            const auto state = WaitForSingleObject(worker, 0);
            if (state == WAIT_TIMEOUT)
                return {};
            if (state != WAIT_OBJECT_0)
                return fail(ErrorKind::InvalidState, "Cannot poll shader worker");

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
} // namespace Eugenix::Vulkan

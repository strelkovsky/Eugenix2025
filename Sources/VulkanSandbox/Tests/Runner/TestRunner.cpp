#include "TestRunner.h"
#include "../Browser/SampleBrowser.h"
#include "../VulkanSampleApp.h"
#include "Render/Vulkan/Environment.h"

#include <filesystem>
#include <format>
#include <iostream>

namespace Eugenix::Vulkan::Runner
{
    int TestRunner::maxFramesInFlight()
    {
        return Swapchain::MAX_FRAMES_IN_FLIGHT;
    }

    void TestRunner::list(bool tutorialsOnly)
    {
        for (const auto& test : samples())
            if (!tutorialsOnly || test.tutorial)
                std::cout << test.key << " - " << test.title << '\n';
    }

    int TestRunner::run(const TestEntry& test) const
    {
        std::cout << "Running " << test.key << " - " << test.title << std::endl;
        auto app = test.make(test.title, frames, options);
        app->configureCapture(capture, test.key, renderDoc);
        app->inspect(resource);
        if (passes)
            app->showPasses();
        if (memory)
            app->showMemory();
        if (pipelines)
            app->showPipelines();
        if (draws)
            app->showDraws();
        if (buffers)
            app->showBuffers();
        if (history)
            app->showHistory(resource.name);
        if (graph)
            app->showGraph(resource.name);
        if (lifetimes)
            app->showLifetimes(resource.name);
        if (sync)
            app->showSync(resource.name, syncPairs);
        if (visualTest)
            app->configureVisualTest(capture.fps);
        if (!benchmark.csv.empty())
            app->configureBenchmark(benchmark, capture.fps);
        if (auto status = app->configureCamera(camera, test.key, capture.fps); !status)
        {
            std::cerr << status.error().message << '\n';
            return EXIT_FAILURE;
        }
        if (hideUi)
            app->hideUi();
        if (inFlight == 1)
            app->useSingleFrame();
        return app->Run(std::format("{} - {}", test.key, test.title));
    }

    int TestRunner::browse() const
    {
        Browser::Catalog catalog(samples());
        const auto directory = environmentVariable(L"LOCALAPPDATA");
        const auto path = std::filesystem::path(directory) / "Eugenix" / "VulkanSandbox" / "favorites.txt";
        if (!directory.empty())
            catalog.load(path);

        bool showInspector = inspector;
        for (;;)
        {
            const TestEntry* chosen{};
            {
                Browser::SampleBrowser browser(catalog, directory.empty() ? std::filesystem::path{} : path, showInspector);
                showInspector = false;
                browser.setFrameLimit(frames);
                browser.configureCapture(capture, "browser", renderDoc);
                if (inFlight == 1)
                    browser.useSingleFrame();
                if (const int result = browser.Run("Sample Browser"))
                    return result;
                chosen = browser.selection();
            }
            if (!chosen)
                return 0;

            // Only one window, ImGui context and Vulkan device exist at a time.
            catalog.message.clear();
            if (run(*chosen))
                catalog.message = std::format("Could not run {}. See console for details.", chosen->label);
        }
    }

    int TestRunner::menu() const
    {
        const TestEntry* last = nullptr;
        for (;;)
        {
            std::cout << "Select Test (q - exit";
            if (last)
                std::cout << ", Enter - rerun \"" << last->key << "\"";
            std::cout << "):\n\n";
            list(false);
            std::cout << "\n> " << std::flush;
            std::string input;
            if (!std::getline(std::cin, input))
                return 0;

            auto first = input.find_first_not_of(" \t\r\n");
            const TestEntry* chosen = last;
            if (first != std::string::npos)
            {
                auto key = input.substr(first, input.find_last_not_of(" \t\r\n") - first + 1);
                if (key == "q" || key == "Q")
                    return 0;
                chosen = findSample(key);
                if (!chosen)
                    std::cout << "Unknown test: \"" << key << "\"\n\n";
            }
            if (!chosen)
                continue;

            last = chosen;
            int result = run(*chosen);
            std::cout << "\nApp exit with code - " << result << "\n\n";
        }
    }

    int TestRunner::launch() const
    {
        std::error_code ec;
        // Enable the installed implicit layer only in this process, before GLFW probes Vulkan.
        if (renderDoc.enabled && !SetEnvironmentVariableW(L"ENABLE_VULKAN_RENDERDOC_CAPTURE", L"1"))
        {
            std::cerr << "Cannot enable RenderDoc Vulkan layer.\n";
            return EXIT_FAILURE;
        }
        std::filesystem::current_path(SANDBOX_ASSETS, ec);
        if (ec)
        {
            std::cerr << "Cannot open assets directory " << SANDBOX_ASSETS << ": " << ec.message() << '\n';
            return EXIT_FAILURE;
        }
        if (selected)
            return run(*selected);
        return browserMode ? browse() : menu();
    }
} // namespace Eugenix::Vulkan::Runner

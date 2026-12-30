#pragma once

#include "Registry.h"
#include "SampleOptions.h"
#include "../Benchmark/Options.h"
#include "../ResourceSelection.h"
#include "Render/Capture/Options.h"

namespace Eugenix::Vulkan::Runner
{
    class TestRunner
    {
      public:
        static void list(bool tutorialsOnly);
        bool parse(int argc, char** argv);
        int launch() const;

      private:
        static int maxFramesInFlight();
        int run(const TestEntry& test) const;
        int browse() const;
        int menu() const;

        const TestEntry* selected{};
        bool browserMode{}, inspector{}, hideUi{};
        int frames{};
        int inFlight = maxFramesInFlight();

        SampleOptions options;
        Capture::Options capture;
        Capture::RenderDocOptions renderDoc;
        Capture::CameraOptions camera;
        Benchmark::Options benchmark;
        bool visualTest{}, passes{}, memory{}, pipelines{}, draws{}, buffers{};
        bool history{}, graph{}, sync{}, syncPairs{}, lifetimes{};
        ResourceSelection resource;
    };
} // namespace Eugenix::Vulkan::Runner

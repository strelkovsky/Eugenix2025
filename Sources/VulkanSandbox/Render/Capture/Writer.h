#pragma once

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <vector>
#include "Render/Vulkan/Result.h"

namespace Eugenix::Vulkan::Capture
{
    struct Options
    {
        std::filesystem::path screenshot, video, directory;
        int shotFrame{}, startFrame{}, fps = 60;
    };

    struct Job
    {
        std::filesystem::path screenshot, video;
        unsigned width{}, height{}, fps{};
        uint64_t index{};
        bool rgba{};
        std::vector<uint8_t> pixels;
    };

    // Only the worker touches COM objects. No Vulkan handles cross the thread boundary.
    class Writer
    {
      public:
        Writer() = default;
        Writer(const Writer&) = delete;
        Writer& operator=(const Writer&) = delete;
        ~Writer();

        Result<> push(Job job);
        Result<> finish();

      private:
        static unsigned __stdcall run(void* context);
        void encode();
        void* _worker{};
        std::mutex _mutex;
        std::condition_variable _changed;
        std::deque<Job> _jobs;
        bool _stop{};
        Result<> _result;
    };
} // namespace Eugenix::Vulkan::Capture

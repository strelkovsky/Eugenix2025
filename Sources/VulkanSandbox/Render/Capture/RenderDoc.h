#pragma once

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <windows.h>
#include "ThirdParty/renderdoc_app.h"
#include "Render/Vulkan/Result.h"

namespace Eugenix::Vulkan::Capture
{
    struct RenderDocOptions
    {
        bool enabled{}, open{};
        int frame = -1;
    };

    class RenderDoc
    {
      public:
        void configure(RenderDocOptions options, std::string_view key, const std::filesystem::path& directory)
        {
            _options = options;
            _key = key;
            _directory = directory / "RenderDoc";
        }

        bool ready() const { return _api != nullptr; }
        bool active() const { return _active; }
        bool automated() const { return _options.frame >= 0; }

        Result<> initialize(VkInstance instance)
        {
            if (!_options.enabled)
                return {};

            // The Vulkan loader owns the layer. Never load a DLL from the working directory.
            auto module = GetModuleHandleW(L"renderdoc.dll");
            auto getApi = module ? reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(module, "RENDERDOC_GetAPI"))
                                 : nullptr;
            void* api{};
            if (!getApi || !getApi(eRENDERDOC_API_Version_1_6_0, &api) || !api)
                return fail(ErrorKind::Unsupported, "RenderDoc API 1.6 unavailable. Check VK_LAYER_RENDERDOC_Capture.");

            _api = static_cast<RENDERDOC_API_1_6_0*>(api);
            _device = RENDERDOC_DEVICEPOINTER_FROM_VKINSTANCE(instance);
            _api->SetCaptureKeys(nullptr, 0);
            _api->SetFocusToggleKeys(nullptr, 0);
            _api->MaskOverlayBits(0, 0);
            std::puts("RenderDoc ready (Ctrl+F8)");
            return {};
        }

        void request()
        {
            if (!automated())
                _requested = true;
        }

        Result<> begin(int64_t frame)
        {
            if (!_requested && (!automated() || frame != _options.frame))
                return {};
            _requested = false;
            if (!_api)
                return fail(ErrorKind::Unsupported, "Start VulkanSandbox with --renderdoc to enable Ctrl+F8");
            if (_api->IsFrameCapturing())
                return fail(ErrorKind::InvalidState, "Another RenderDoc capture is active");

            std::error_code ec;
            std::filesystem::create_directories(_directory, ec);
            if (ec)
                return fail(ErrorKind::Asset, "Cannot create RenderDoc directory: " + ec.message());

            const auto time = std::chrono::system_clock::now().time_since_epoch();
            const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(time).count();
            const auto stem = std::format("{}-frame-{}-{}-{}", _key, frame, stamp, GetCurrentProcessId());
            const auto path = (_directory / stem).u8string();
            _api->SetCaptureFilePathTemplate(reinterpret_cast<const char*>(path.c_str()));
            _index = _api->GetNumCaptures();
            // The runner has one window per instance. Match that instance even during browser re-entry.
            _api->StartFrameCapture(_device, nullptr);
            if (!_api->IsFrameCapturing())
                return fail(ErrorKind::InvalidState, "RenderDoc failed to start Vulkan capture");

            _active = true;
            _api->SetCaptureTitle(std::format("VulkanSandbox | {} | frame {}", _key, frame).c_str());
            return {};
        }

        void discard()
        {
            if (_active)
            {
                _api->DiscardFrameCapture(_device, nullptr);
                _active = false;
                _requested = true;
            }
        }

        Result<> end()
        {
            _active = false;
            uint32_t length{};
            if (!_api->EndFrameCapture(_device, nullptr) ||
                !_api->GetCapture(_index, nullptr, &length, nullptr) || !length)
                return fail(ErrorKind::Asset, "RenderDoc did not save the capture");

            std::string path(size_t(length) + 1, '\0');
            if (!_api->GetCapture(_index, path.data(), &length, nullptr))
                return fail(ErrorKind::Asset, "RenderDoc capture path unavailable");
            path.resize(std::strlen(path.c_str()));
            std::error_code ec;
            const std::filesystem::path file(reinterpret_cast<const char8_t*>(path.c_str()));
            if (!std::filesystem::file_size(file, ec) || ec)
                return fail(ErrorKind::Asset, "Missing or empty RenderDoc capture: " + path);

            _saved = true;
            std::printf("RenderDoc saved: %s\n", path.c_str());
            if (_options.open)
            {
                const auto pid = _api->LaunchReplayUI(0, std::format("\"{}\"", path).c_str());
                if (!pid)
                    return fail(ErrorKind::Initialization, "Could not launch RenderDoc UI");
                std::printf("RenderDoc UI PID %u\n", pid);
            }
            return {};
        }

        Result<> finish()
        {
            discard();
            if (automated() && !_saved)
                return fail(ErrorKind::InvalidState, "Requested RenderDoc frame was not captured");
            return {};
        }

      private:
        RenderDocOptions _options;
        std::string _key;
        std::filesystem::path _directory;
        RENDERDOC_API_1_6_0* _api{};
        RENDERDOC_DevicePointer _device{};
        uint32_t _index{};
        bool _requested{}, _active{}, _saved{};
    };
}

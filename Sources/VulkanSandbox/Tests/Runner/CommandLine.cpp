#include "TestRunner.h"
#include "ViewerArguments.h"

#include <algorithm>
#include <charconv>
#include <climits>
#include <filesystem>
#include <iostream>

namespace Eugenix::Vulkan::Runner
{
    bool TestRunner::parse(int argc, char** argv)
    {
        int next = 1;
        const std::string_view first = argc > 1 ? argv[1] : "";
        inspector = first == "--gpu";
        browserMode = argc == 1 || first == "--browser" || inspector ||
                      first == "--renderdoc" || first == "--renderdoc-open";
        if (first == "--browser" || first == "--console" || inspector)
            ++next;
        else if (!browserMode && next < argc && first != "--frames" && first != "--frames-in-flight" && first != "--no-ui")
        {
            if (std::string_view(argv[next]) == "--sample")
                ++next;
            if (next == argc || !(selected = findSample(argv[next++])))
            {
                std::cerr << "Missing or unknown test. Use --list-all.\n";
                return false;
            }
        }

        options.viewer = makeViewerOptions();
        const auto id = selected ? selected->key : std::string_view{};
        bool hasWarmup = false;
        bool hasShotFrame = false, hasStartFrame = false;
        while (next < argc)
        {
            std::string_view key = argv[next++];
            if (key == "--renderdoc" || key == "--renderdoc-open")
            {
                renderDoc.enabled = true;
                renderDoc.open |= key == "--renderdoc-open";
                continue;
            }
            const auto flag = viewerFlag(*options.viewer, id, key);
            if (flag == Argument::Invalid)
                return false;
            if (flag == Argument::Accepted)
                continue;
            if (key == "--sync" || key == "--sync-pairs")
            {
                sync = true;
                syncPairs = key == "--sync-pairs";
                continue;
            }
            if (key == "--lifetimes")
            {
                lifetimes = true;
                continue;
            }
            if (key == "--graph")
            {
                graph = true;
                continue;
            }
            if (key == "--history")
            {
                history = true;
                continue;
            }
            if (key == "--buffers")
            {
                buffers = true;
                continue;
            }
            if (key == "--draws")
            {
                draws = true;
                continue;
            }
            if (key == "--pipelines")
            {
                pipelines = true;
                continue;
            }
            if (key == "--memory")
            {
                memory = true;
                continue;
            }
            if (key == "--passes" || key == "--timeline")
            {
                passes = true;
                continue;
            }
            if (key == "--visual-test")
            {
                visualTest = true;
                continue;
            }
            if (key == "--camera-loop")
            {
                camera.loop = true;
                continue;
            }
            if (key == "--no-ui")
            {
                hideUi = true;
                continue;
            }
            if (next == argc)
                return false;
            std::string_view value = argv[next++];
            const auto argument = viewerValue(options, id, key, value);
            if (argument == Argument::Invalid)
                return false;
            if (argument == Argument::Accepted)
                continue;
            if (key == "--inspect" && !value.empty())
            {
                resource.name = value;
                continue;
            }
            if (key == "--screenshot" || key == "--video" || key == "--capture-dir" ||
                key == "--camera-record" || key == "--camera-play" || key == "--benchmark-csv")
            {
                // Resolve relative paths before switching to the assets directory.
                std::error_code ec;
                const auto path = std::filesystem::absolute(value, ec);
                if (ec || value.empty())
                    return false;
                if (key == "--benchmark-csv")
                    benchmark.csv = path;
                else if (key == "--camera-record")
                    camera.record = path;
                else if (key == "--camera-play")
                    camera.play = path;
                else if (key == "--capture-dir")
                    capture.directory = path;
                else if (key == "--screenshot" && path.extension() == ".png")
                    capture.screenshot = path;
                else if (key == "--video" && path.extension() == ".mp4")
                    capture.video = path;
                else
                {
                    std::cerr << "Use --screenshot file.png or --video file.mp4.\n";
                    return false;
                }
                continue;
            }

            int count{};
            auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), count);
            if (error != std::errc{} || end != value.data() + value.size() || count < 0)
                return false;
            if (key == "--inspect-mip")
                resource.mip = count;
            else if (key == "--inspect-layer")
                resource.layer = count;
            else if (key == "--frames" && count > 0)
                frames = count;
            else if (key == "--frames-in-flight" && count > 0 && count <= Swapchain::MAX_FRAMES_IN_FLIGHT)
                inFlight = count;
            else if (key == "--fps" && count > 0 && count <= 120)
                capture.fps = count;
            else if (key == "--warmup")
            {
                benchmark.warmup = count;
                hasWarmup = true;
            }
            else if (key == "--camera-warmup")
                camera.warmup = count;
            else if (key == "--renderdoc-frame" && count < INT_MAX)
            {
                renderDoc.enabled = true;
                renderDoc.frame = count;
            }
            else if (key == "--shot-frame")
            {
                capture.shotFrame = count;
                hasShotFrame = true;
            }
            else if (key == "--start-frame")
            {
                capture.startFrame = count;
                hasStartFrame = true;
            }
            else
                return false;
        }

        if (!validateViewer(*options.viewer))
            return false;
        if (resource.name.empty() && (resource.mip || resource.layer))
            return false;
        if ((passes || memory || pipelines ||
             draws || buffers || history || graph || sync ||
             lifetimes || !resource.name.empty()) &&
            (!selected || hideUi || visualTest || !benchmark.csv.empty() || renderDoc.enabled))
            return false;

        const bool video = !capture.video.empty(), shot = !capture.screenshot.empty();
        if (visualTest && (!selected || !shot || video || !camera.record.empty()))
        {
            std::cerr << "Use SAMPLE --visual-test --screenshot file.png [--shot-frame N].\n";
            return false;
        }
        if ((hasWarmup && benchmark.csv.empty()) ||
            (!benchmark.csv.empty() && (!selected || frames > 1000000 || !benchmark.warmup ||
                                        benchmark.warmup >= unsigned(frames) || video || shot || !camera.record.empty())))
        {
            std::cerr << "Use SAMPLE --benchmark-csv file.csv --frames N --warmup W (1 <= W < N <= 1000000)"
                         " without video, screenshots or camera recording.\n";
            return false;
        }
        // A diagnostic replay needs the same input, seeds and overlay settings as the original PNG.
        // Keep interactive captures and the timed benchmark path separate.
        if (renderDoc.enabled && (!benchmark.csv.empty() ||
            (visualTest && (renderDoc.frame < 0 || renderDoc.frame != capture.shotFrame))))
        {
            std::cerr << "RenderDoc requires a separate run from --benchmark-csv and matching "
                         "--renderdoc-frame and --shot-frame for --visual-test.\n";
            return false;
        }
        if (renderDoc.frame >= 0 && (!selected || (frames && renderDoc.frame >= frames)))
        {
            std::cerr << "Use SAMPLE --renderdoc-frame N with 0 <= N < frames.\n";
            return false;
        }
        if (!video && !frames)
        {
            if (shot && capture.shotFrame < INT_MAX)
                frames = capture.shotFrame + 1;
            frames = std::max(frames, renderDoc.frame + 1);
        }
        if ((!camera.record.empty() && (!frames || !camera.play.empty())) ||
            ((!camera.record.empty() || !camera.play.empty()) && !selected) ||
            ((camera.loop || camera.warmup) && camera.play.empty()))
        {
            std::cerr << "Select a sample and use --camera-record path --frames N or --camera-play path [--camera-loop] [--camera-warmup N].\n";
            return false;
        }
        if (((video || shot) && !selected) || (hasShotFrame && !shot) || (hasStartFrame && !video) ||
            (video && capture.startFrame >= frames) || (shot && capture.shotFrame >= frames))
        {
            std::cerr << "Capture needs a sample key, --frames for video and frame indices in [0, frames).\n";
            return false;
        }
        return true;
    }
} // namespace Eugenix::Vulkan::Runner

#pragma once

#include "Tutorials/SampleApp.h"
#include <glm/gtc/packing.hpp>
#include <algorithm>
#include <cmath>
#include <format>

namespace Eugenix::Vulkan::Tutorial
{
    class VectorProductApp final : public SampleApp
    {
      public:
        VectorProductApp(const char* title, int frames) : SampleApp(title, 0, frames)
        {
            _config.window = {title, 1040, 680};
            _config.debug.showRenderStats = false;
            _config.vulkan.shaderFloat16 = _mode != L"portable";
            _config.vulkan.fp16VectorWidth = _mode == L"auto" || _mode.empty() ? width : 0;
            _maxGpuCheckpoints = 4; // Before dispatch, after each variant, after presentation.
        }

      private:
        static constexpr uint32_t width = 16, batch = 65536, pairs = width / 2;
        static constexpr uint32_t warmup = 16, samples = 120;
        const std::wstring _mode = environmentVariable(L"EUGENIX_VK_VECTOR");
        bool _cooperative{}, _verified{};
        uint32_t _recorded{}, _completed{}, _readbackSlot{}, _stale{};
        const char* _baseline{};
        Buffer *_weights{}, *_inputs{};
        struct Kernel
        {
            Buffer *output{}, *readback{};
            std::array<float, width * width> preview{};
            std::array<double, samples> timing{};
            double median{};
        };
        Kernel _plain, _nv;
        std::array<float, width * width> _matrix{};
        std::vector<float> _expected;

        Result<Buffer*> local(size_t bytes, const void* initial = nullptr)
        {
            auto& target = buffers.emplace_back();
            const auto transfer = initial ? VK_BUFFER_USAGE_TRANSFER_DST_BIT : VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            EX_TRY(target.init(_device, _deviceMemoryProperties, bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | transfer,
                               nullptr, BufferMemory::DeviceLocal));
            if (initial)
                EX_TRY(queueGeometry(target, initial));
            return &target;
        }

        void makeInputs(std::array<uint32_t, width * pairs>& weights, std::vector<uint32_t>& inputs)
        {
            // Multiples of 1/8 in [-0.5, 0.5]. Even the largest partial sum is exactly
            // representable in half precision, irrespective of the GPU reduction order.
            uint32_t seed = 82;
            auto next = [&]()
            {
                seed = 1664525u * seed + 1013904223u;
                return float(int((seed >> 16) % 9) - 4) / 8.f;
            };
            for (float& value : _matrix)
                value = next();
            for (size_t i = 0; i < weights.size(); ++i)
                weights[i] = packHalf2x16(vec2(_matrix[2 * i], _matrix[2 * i + 1]));

            inputs.resize(batch * pairs);
            _expected.assign(batch * width, 0.f);
            for (uint32_t i = 0; i < batch; ++i)
            {
                std::array<float, width> x;
                for (auto& value : x)
                    value = next();
                for (uint32_t k = 0; k < pairs; ++k)
                    inputs[i * pairs + k] = packHalf2x16(vec2(x[2 * k], x[2 * k + 1]));
                for (uint32_t row = 0; row < width; ++row)
                    for (uint32_t k = 0; k < width; ++k)
                        _expected[i * width + row] += _matrix[row * width + k] * x[k];
            }
        }

        void shadersReloaded(const std::set<std::string>& changed, const PipelineStats&) override
        {
            if (!changed.contains(_baseline) && !changed.contains("VectorProduct_COOPERATIVE.comp"))
                return;

            // The input buffers are immutable. Rebuild only the discarded CPU reference.
            std::array<uint32_t, width * pairs> weights;
            std::vector<uint32_t> inputs;
            makeInputs(weights, inputs);
            _verified = false;
            _recorded = _completed = 0;
            _stale = frameCount() - 1;
            _readbackSlot = _frameIndex;
            _plain.median = _nv.median = 0;
            _plain.preview = _nv.preview = {};
        }

        Result<> prepareSample() override
        {
            if (!_mode.empty() && _mode != L"auto" && _mode != L"compute" && _mode != L"portable")
                return fail(ErrorKind::Initialization, "EUGENIX_VK_VECTOR must be auto, compute or portable");

            uint32_t count{};
            vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &count, nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            vkGetPhysicalDeviceQueueFamilyProperties(_physicalDevice, &count, families.data());
            if (!(families[*_queueFamilyIndices.graphics].queueFlags & VK_QUEUE_COMPUTE_BIT))
                return fail(ErrorKind::Unsupported, "Vector product needs a compute-capable graphics queue");

            _cooperative = _config.vulkan.fp16VectorWidth == width;
            _baseline = _config.vulkan.shaderFloat16 ? "VectorProduct_HALF_MATH.comp" : "VectorProduct.comp";
            std::printf("Vector product | %ux%u | batch %u | baseline %s | NV %s\n", width, width, batch,
                        _config.vulkan.shaderFloat16 ? "FP16" : "FP32", _cooperative ? "on" : "off");

            std::array<uint32_t, width * pairs> weights;
            std::vector<uint32_t> inputs;
            makeInputs(weights, inputs);

            constexpr auto bytes = batch * pairs * sizeof(uint32_t);
            EX_ASSIGN(_weights, local(sizeof(weights), weights.data()));
            EX_ASSIGN(_inputs, local(bytes, inputs.data()));
            EX_ASSIGN(_plain.output, local(bytes));
            EX_ASSIGN(_plain.readback, storage(bytes));
            if (_cooperative)
            {
                EX_ASSIGN(_nv.output, local(bytes));
                EX_ASSIGN(_nv.readback, storage(bytes));
            }
            return {};
        }

        Result<> verify(Kernel& kernel, const char* label)
        {
            std::span<uint32_t> data;
            EX_ASSIGN(data, kernel.readback->mapped<uint32_t>());
            for (size_t i = 0; i < data.size(); ++i)
            {
                const auto pair = unpackHalf2x16(data[i]);
                for (int j = 0; j < 2; ++j)
                {
                    const size_t index = 2 * i + j;
                    if (pair[j] != _expected[index])
                        return fail(ErrorKind::InvalidState,
                                    std::format("{} mismatch at vector {}, row {}: GPU {}, CPU {}",
                                                label, index / width, index % width, pair[j], _expected[index]));
                    if (index < kernel.preview.size())
                        kernel.preview[index] = pair[j];
                }
            }
            std::printf("Vector verified %s | %zu values | max absolute error 0\n", label, _expected.size());
            return {};
        }

        void sampleResources(ResourceCatalog& list) override
        {
            list.add("Matrix weights", _weights);
            list.add("Input vectors", _inputs);
            list.add("Compute products", _plain.output);
            list.add("Cooperative products", _nv.output);
        }

        Result<> runKernel(Kernel& kernel, const char* name)
        {
            markPass(cmd, name);
            using Access = PassInspector::Access;
            Inputs inputs{_weights, _inputs, kernel.output};
            inputs.storageAccess = {Access::Input, Access::Input, Access::Target};
            EX_TRY(dispatch(name, inputs, {}, batch / 64));
            return gpuCheckpoint(cmd);
        }

        Result<> drawSample() override
        {
            // The readback slot's fence has signaled. Read back once, outside the measured intervals.
            if (!_verified && _recorded && _frameIndex == _readbackSlot)
            {
                EX_TRY(verify(_plain, "compute"));
                if (_cooperative)
                    EX_TRY(verify(_nv, "NV"));
                _verified = true;
                _expected.clear();
                _expected.shrink_to_fit();
            }

            EX_TRY(gpuCheckpoint(cmd));
            if (_cooperative && (_recorded & 1))
                EX_TRY(runKernel(_nv, "VectorProduct_COOPERATIVE.comp"));
            EX_TRY(runKernel(_plain, _baseline));
            if (_cooperative && !(_recorded & 1))
                EX_TRY(runKernel(_nv, "VectorProduct_COOPERATIVE.comp"));

            if (_recorded++ == 0)
            {
                EX_TRY(_plain.output->copyTo(cmd, *_plain.readback));
                if (_cooperative)
                    EX_TRY(_nv.output->copyTo(cmd, *_nv.readback));
                barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            }
            begin({color});
            end();
            return {};
        }

        void onFrameComplete(RenderStats&, std::span<const double> intervals) override
        {
            // Older slots can still publish statistics after the pipeline swap.
            if (_stale)
            {
                --_stale;
                return;
            }
            const auto frame = _completed++;
            if (frame < warmup)
                return;
            if (intervals.size() < (_cooperative ? 3u : 2u))
            {
                if (frame == warmup)
                    std::printf("Vector GPU timestamps unavailable\n");
                return;
            }
            const auto slot = (frame - warmup) % samples;
            const bool nvFirst = _cooperative && (frame & 1);
            _plain.timing[slot] = intervals[nvFirst ? 2 : 1] * 1000;
            if (_cooperative)
                _nv.timing[slot] = intervals[nvFirst ? 1 : 2] * 1000;
            if (slot + 1 != samples)
                return;

            auto median = [](auto times)
            {
                std::ranges::sort(times);
                return (times[samples / 2 - 1] + times[samples / 2]) * .5;
            };
            _plain.median = median(_plain.timing);
            _nv.median = median(_nv.timing);
            std::printf("Vector GPU median | %u frames | compute %.3f us", samples, _plain.median);
            if (_nv.median > 0)
                std::printf(" | NV %.3f us | %.3fx", _nv.median, _plain.median / _nv.median);
            std::printf("\n");
        }

        static void heatmap(const char* label, const std::array<float, width * width>& values)
        {
            ImGui::BeginGroup();
            ImGui::TextUnformatted(label);
            ImGui::Spacing();
            const auto start = ImGui::GetCursorScreenPos();
            constexpr float cell = 15.f, size = width * cell;
            auto* draw = ImGui::GetWindowDrawList();
            for (size_t i = 0; i < values.size(); ++i)
            {
                const auto x = start.x + cell * (i % width);
                const auto y = start.y + cell * (i / width);
                const auto t = std::min(std::abs(values[i]) * 1.6f, 1.f);
                const ImVec4 tint = values[i] < 0 ? ImVec4(.14f + .86f * t, .17f + .34f * t, .23f, 1)
                                                  : ImVec4(.14f, .17f + .70f * t, .23f + .65f * t, 1);
                draw->AddRectFilled({x, y}, {x + cell - 1, y + cell - 1}, ImGui::GetColorU32(tint), 2.f);
            }
            ImGui::Dummy({size, size});
            if (ImGui::IsItemHovered())
            {
                const auto mouse = ImGui::GetMousePos();
                const auto col = uint32_t((mouse.x - start.x) / cell);
                const auto row = uint32_t((mouse.y - start.y) / cell);
                if (row < width && col < width)
                    ImGui::SetTooltip("[%u, %u]  %.5f", row, col, values[row * width + col]);
            }
            ImGui::EndGroup();
        }

        void timingBar(const char* label, double time, ImVec4 tint) const
        {
            ImGui::TextUnformatted(label);
            ImGui::SameLine(179);
            ImGui::PushStyleColor(ImGuiCol_PlotHistogram, tint);
            ImGui::ProgressBar(float(time / std::max(_plain.median, _nv.median)), {485, 13}, "");
            ImGui::PopStyleColor();
            ImGui::SameLine(680);
            ImGui::Text("%.2f us", time);
        }

        Result<> drawGui() override
        {
            const auto display = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowPos({display.x * .5f, display.y * .5f}, ImGuiCond_Always, {.5f, .5f});
            ImGui::SetNextWindowSize({std::min(850.f, display.x), std::min(516.f, display.y)});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, {.047f, .071f, .11f, 1});
            ImGui::PushStyleColor(ImGuiCol_Border, {.21f, .29f, .37f, 1});
            ImGui::PushStyleColor(ImGuiCol_FrameBg, {.12f, .15f, .20f, 1});
            ImGui::PushStyleColor(ImGuiCol_TextDisabled, {.65f, .72f, .79f, 1});
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {24, 20});
            if (ImGui::Begin("Vector product", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_HorizontalScrollbar))
            {
                ImGui::TextColored({.35f, .87f, .9f, 1}, "82    /    MATRIX  x  VECTOR");
                ImGui::SameLine(420);
                ImGui::TextDisabled("%s", _deviceProperties.deviceName);
                ImGui::Spacing();
                ImGui::Text("16 x 16 weights     /     65,536 vectors     /     packed FP16     /     64 threads per group");
                ImGui::Separator();
                ImGui::Spacing();
                heatmap("Weights", _matrix);
                ImGui::SameLine(302);
                heatmap("Compute   /   first 16 vectors", _plain.preview);
                ImGui::SameLine(580);
                if (_cooperative)
                    heatmap("Cooperative   /   first 16 vectors", _nv.preview);
                else
                    ImGui::TextDisabled("NV path inactive");
                ImGui::Spacing();
                ImGui::TextDisabled("Orange: negative     Cyan: positive     Hover over a cell to inspect its value.");
                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();
                if (_verified)
                    ImGui::TextColored({.55f, .9f, .63f, 1}, "CPU reference matched     /     1,048,576 values per kernel");
                else
                    ImGui::TextUnformatted("Waiting for GPU readback...");
                if (_visualTest)
                    ImGui::TextDisabled("GPU timing hidden during visual testing");
                else if (_plain.median > 0)
                {
                    ImGui::Spacing();
                    ImGui::TextDisabled("Median GPU time over %u frames", samples);
                    if (_nv.median > 0)
                    {
                        ImGui::SameLine(580);
                        ImGui::Text("Compute / NV     %.2fx", _plain.median / _nv.median);
                    }
                    ImGui::Spacing();
                    timingBar(_config.vulkan.shaderFloat16 ? "Compute FP16" : "Compute FP32",
                              _plain.median, {.48f, .59f, .79f, 1});
                    if (_nv.median > 0)
                        timingBar("NV cooperative FP16", _nv.median, {.23f, .78f, .73f, 1});
                }
                else if (_completed < warmup + samples)
                    ImGui::Text("Warmup and timing     %u / %u frames", _completed, warmup + samples);
                else
                    ImGui::TextDisabled("GPU timing unavailable");
            }
            ImGui::End();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(4);
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial

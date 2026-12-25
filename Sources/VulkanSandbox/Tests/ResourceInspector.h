#pragma once

#include <bit>
#include <deque>
#include <format>
#include <unordered_set>
#include "ImGuiLayer.h"
#include "ResourceSnapshot.h"
#include "BufferDecode.h"

namespace Eugenix::Vulkan
{
    // Rebuilt on demand. Entries never outlive a call to draw() or record().
    struct ResourceCatalog
    {
        struct Entry
        {
            std::string name;
            Texture* image{};
            const Buffer* buffer{};
            BufferView::PositionDecoder position;
            VkFormat transientFormat{};
        };
        std::vector<Entry> entries;
        std::unordered_set<const void*> known;
        std::unordered_set<Texture*> flipped;

        void add(std::string name, Texture* image)
        {
            if (image && known.insert(image).second && image->handle())
                entries.push_back({std::move(name), image});
        }

        // Opt in only when the contents are never carried between frames.
        void transient(std::string name, Texture* image)
        {
            const auto count = entries.size();
            add(std::move(name), image);
            if (entries.size() != count && image->layers == 1 && image->levels == 1 && image->slices() == 1 &&
                image->samples == VK_SAMPLE_COUNT_1_BIT && image->format != depthFormat && image->format != VK_FORMAT_D32_SFLOAT)
                entries.back().transientFormat = image->format;
        }

        void add(std::string name, const Buffer* buffer, BufferView::PositionDecoder position = {})
        {
            if (buffer && known.insert(buffer).second && buffer->handle())
                entries.push_back({std::move(name), nullptr, buffer, std::move(position)});
        }

        void gbuffer(Texture* normals, Texture* albedo, Texture* position, Texture* uv = nullptr)
        {
            transient("G-Buffer albedo", albedo);
            transient("G-Buffer normals", normals);
            transient(position && position->format == VK_FORMAT_D32_SFLOAT ? "G-Buffer depth" : "G-Buffer position", position);
            transient("G-Buffer UV", uv);
        }

        static const char* type(const Buffer& buffer)
        {
            auto usage = buffer.usage();
            if ((usage & VK_BUFFER_USAGE_INDEX_BUFFER_BIT) && (usage & VK_BUFFER_USAGE_VERTEX_BUFFER_BIT))
                return "Multipurpose";
            if (usage & VK_BUFFER_USAGE_INDEX_BUFFER_BIT) return "Index";
            if (usage & VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) return "Vertex";
            if (usage & VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT) return "Indirect";
            if (usage & VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT) return "Uniform";
            if (usage & VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) return "Storage";
            return "Buffer";
        }
    };

    class ResourceInspector
    {
      public:
        struct Selection
        {
            std::string name;
            int mip{}, layer{};
            size_t offset{};
        };
        Selection selected;
        std::string viewBuffer, viewHistory;
        bool open{};

        void select(Selection resource)
        {
            selected = std::move(resource);
            open = _focus = _orient = true;
            _filter.Clear();
            _channel = 0;
            _gain = 0;
            invalidate();
        }

        void detach(VkDevice device)
        {
            if (_descriptor)
                ImGui_ImplVulkan_RemoveTexture(_descriptor);
            if (_sampler)
                vkDestroySampler(device, _sampler, nullptr);
            _descriptor = {};
            _sampler = {};
            _preview.reset();
            _uploads.clear();
            _snapshot.reset();
            _lastUse.reset();
            std::vector<uint32_t>().swap(_rgba);
            invalidate();
        }

        bool requested() const { return _request; }

        void complete(VkDevice device, unsigned slot)
        {
            // The last UI submission also follows any outstanding snapshot on this graphics queue.
            if (!open && _lastUse == slot)
            {
                detach(device);
                return;
            }
            if (!_snapshot || _snapshot->pending != slot)
                return;
            _snapshot->pending.reset();
            if (_discard || !open)
                return;
            if (auto result = _snapshot->resolve(); !result)
                _error = result.error().message;
            else
            {
                if (!_ready)
                {
                    std::printf("GPU inspector: %s mip=%d layer=%d offset=%zu bytes=%zu preview=%ux%u\n",
                                selected.name.c_str(), selected.mip, selected.layer, selected.offset,
                                _snapshot->length, _snapshot->width, _snapshot->height);
                    if (_snapshot->width)
                        std::printf("GPU inspector range: %.8g %.8g\n", _snapshot->low, _snapshot->high);
                    std::fflush(stdout);
                }
                _ready = _dirty = true;
            }
        }

        void record(const ResourceCatalog& list, VkDevice device, VkPhysicalDevice gpu,
                    const VkPhysicalDeviceMemoryProperties& memory, VkCommandBuffer cmd, unsigned slot)
        {
            _request = false;
            if (!open)
                return;
            for (const auto& entry : list.entries)
            {
                if (entry.name != selected.name)
                    continue;
                if (!_snapshot)
                    _snapshot.emplace();
                Result<> status;
                if (auto* image = entry.image)
                {
                    if (!formatName(image->format))
                    {
                        _error = "No preview for this format.";
                        return;
                    }
                    if (image->layout == VK_IMAGE_LAYOUT_UNDEFINED || unsigned(selected.mip) >= image->levels ||
                        unsigned(selected.layer) >= std::max(image->layers, image->slices()))
                        return;
                    status = _snapshot->copy(device, gpu, memory, cmd, *image, selected.mip, selected.layer);
                }
                else
                {
                    if (selected.offset >= entry.buffer->size())
                        return;
                    status = _snapshot->copy(device, memory, cmd, *entry.buffer, selected.offset);
                }
                if (status)
                {
                    _snapshot->pending = slot;
                    _discard = false;
                    _next = ImGui::GetTime() + .25;
                }
                else
                {
                    _error = status.error().message;
                    std::printf("GPU inspector skipped %s: %s\n", selected.name.c_str(), _error.c_str());
                }
                return;
            }
        }

        void draw(const ResourceCatalog& list, VkDevice device, const VkPhysicalDeviceMemoryProperties& memory,
                  VkCommandBuffer cmd, unsigned slot)
        {
            _request = false;
            _lastUse = slot;
            if (_focus)
                ImGui::SetNextWindowFocus();
            _focus = false;
            auto size = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowSize({std::min(946.f, size.x - 24), std::min(640.f, size.y - 24)}, ImGuiCond_Appearing);
            ImGui::SetNextWindowPos({size.x * .5f, size.y * .5f}, ImGuiCond_Appearing, {.5f, .5f});
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.065f, .083f, .106f, 1.f));
            if (ImGui::Begin("GPU Resource Inspector    [Ctrl+F3]", &open, ImGuiWindowFlags_NoSavedSettings))
            {
                const ResourceCatalog::Entry* current{};
                ImGui::BeginChild("Catalog", {std::min(240.f, ImGui::GetContentRegionAvail().x * .31f), 0},
                                  ImGuiChildFlags_Borders);
                ImGui::SetNextItemWidth(-1);
                if (ImGui::InputTextWithHint("##Filter", "Search resources...", _filter.InputBuf, sizeof(_filter.InputBuf)))
                    _filter.Build();
                ImGui::TextDisabled("%zu resources", list.entries.size());
                ImGui::BeginChild("Resources");
                for (bool images : {true, false})
                {
                    ImGui::SeparatorText(images ? "Images" : "Buffers");
                    for (auto& item : list.entries)
                    {
                        if (bool(item.image) != images)
                            continue;
                        const bool match = _filter.PassFilter(item.name.c_str());
                        if (match && (ImGui::Selectable(item.name.c_str(), selected.name == item.name) ||
                                      selected.name.empty()))
                        {
                            selected = {item.name};
                            _orient = true;
                            _channel = 0;
                            _gain = 0;
                            invalidate();
                        }
                        if (selected.name == item.name)
                            current = &item;
                    }
                }
                ImGui::EndChild();
                ImGui::EndChild();
                ImGui::SameLine();
                ImGui::BeginChild("Details");
                if (!current)
                {
                    invalidate();
                    ImGui::TextWrapped("%s", selected.name.empty() ? "No sample resources available." :
                                       "Resource unavailable. Select another item or enable its render pass.");
                }
                else
                {
                    ImGui::TextColored({.46f, .84f, 1, 1}, "%s", selected.name.c_str());
                    ImGui::SameLine();
                    ImGui::Checkbox("Live  4 Hz", &_live);
                    ImGui::SameLine();
                    if (ImGui::Button("History"))
                        viewHistory = selected.name;
                    ImGui::SameLine();
                    if (ImGui::Button("Refresh"))
                        invalidate();
                    ImGui::Separator();
                    if (current->image)
                    {
                        if (_orient)
                        {
                            _flip = list.flipped.contains(current->image);
                            _orient = false;
                        }
                        imageControls(*current->image);
                    }
                    else
                        bufferControls(*current->buffer);
                    if (!_error.empty())
                        ImGui::TextWrapped("%s", _error.c_str());
                    else
                    {
                        const bool pending = _snapshot && _snapshot->pending.has_value();
                        _request = !pending && (!_ready || (_live && ImGui::GetTime() >= _next));
                        if (!_ready)
                            ImGui::TextDisabled("%s", pending ? "Reading GPU snapshot..." : "Waiting for sample data...");
                        else if (!current->image)
                            showBytes();
                        else
                        {
                            if (_dirty)
                            {
                                if (auto result = upload(device, memory, cmd, slot); !result)
                                    _error = result.error().message;
                                else
                                    _dirty = false;
                            }
                            if (!_dirty)
                                showImage();
                        }
                    }
                }
                ImGui::EndChild();
            }
            ImGui::End();
            ImGui::PopStyleColor();
        }

      private:
        using Snapshot = ResourceSnapshot;
        ImGuiTextFilter _filter;
        std::optional<unsigned> _lastUse;
        std::optional<Snapshot> _snapshot;
        std::optional<Texture> _preview;
        std::deque<std::optional<Buffer>> _uploads;
        std::vector<uint32_t> _rgba;
        VkSampler _sampler{};
        VkDescriptorSet _descriptor{};
        bool _focus{}, _orient = true, _live = true, _ready{}, _request{}, _discard{}, _dirty{}, _fit = true, _flip{};
        int _channel{}, _mode{};
        float _gain{};
        double _next{};
        std::string _error;

        void invalidate()
        {
            _ready = _request = false;
            _discard = true;
            _error.clear();
        }

        static const char* formatName(VkFormat format)
        {
            switch (format)
            {
                case hdr: return "RGBA16 float";
                case depthFormat: return "D32 float + S8";
                case VK_FORMAT_D32_SFLOAT: return "D32 float";
                case VK_FORMAT_R32_SFLOAT: return "R32 float";
                case VK_FORMAT_R16_SFLOAT: return "R16 float";
                case VK_FORMAT_R16G16_SFLOAT: return "RG16 float";
                case VK_FORMAT_R8_UNORM: return "R8 UNORM";
                case VK_FORMAT_R8G8B8A8_UNORM: return "RGBA8 UNORM";
                case VK_FORMAT_R8G8B8A8_SRGB: return "RGBA8 sRGB";
                case VK_FORMAT_BC5_UNORM_BLOCK: return "BC5 UNORM";
                case VK_FORMAT_BC7_SRGB_BLOCK: return "BC7 sRGB";
                case VK_FORMAT_BC7_UNORM_BLOCK: return "BC7 UNORM";
                default: return nullptr;
            }
        }

        void imageControls(const Texture& image)
        {
            const auto* name = formatName(image.format);
            ImGui::Text("%s   %u x %u   %u mip(s)   %ux   %.2f MiB", name ? name : "Other",
                        image.extent.width, image.extent.height, image.levels, unsigned(image.samples),
                        image.allocationBytes() / 1048576.);
            const int levels = int(image.levels), layers = int(std::max(image.layers, image.slices()));
            if (selected.mip >= levels || selected.layer >= layers)
            {
                selected.mip = selected.layer = 0;
                invalidate();
            }
            if (levels > 1)
            {
                ImGui::SetNextItemWidth(158);
                if (ImGui::SliderInt("Mip", &selected.mip, 0, levels - 1, "%d", ImGuiSliderFlags_AlwaysClamp))
                    invalidate();
                ImGui::SameLine();
                ImGui::TextDisabled("%u x %u", std::max(1u, image.extent.width >> selected.mip),
                                    std::max(1u, image.extent.height >> selected.mip));
            }
            if (layers > 1)
            {
                ImGui::SetNextItemWidth(158);
                if (image.layers == 6 ? ImGui::Combo("Face", &selected.layer, "+X\0-X\0+Y\0-Y\0+Z\0-Z\0") :
                    ImGui::SliderInt("Slice", &selected.layer, 0, layers - 1, "%d", ImGuiSliderFlags_AlwaysClamp))
                    invalidate();
            }
            ImGui::SetNextItemWidth(88);
            _dirty |= ImGui::Combo("##Channel", &_channel, "RGB\0Red\0Green\0Blue\0Alpha\0Signed\0");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(128);
            _dirty |= ImGui::SliderFloat("EV", &_gain, -8, 8, "%+.1f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SameLine();
            ImGui::Checkbox("Flip Y", &_flip);
            if (_ready && _snapshot->scalar)
            {
                ImGui::SameLine();
                _dirty |= ImGui::Checkbox("Auto range", &_fit);
                ImGui::TextDisabled("R range   %.7g ... %.7g", _snapshot->low, _snapshot->high);
            }
        }

        void bufferControls(const Buffer& buffer)
        {
            ImGui::Text("%s   %zu bytes   /   256 bytes per page", ResourceCatalog::type(buffer), buffer.size());
            const size_t last = (buffer.size() - 1) / Snapshot::pageSize;
            uint64_t page = selected.offset / Snapshot::pageSize;
            if (ImGui::Button("<") && page)
                --page;
            ImGui::SameLine();
            if (ImGui::Button(">") && page < last)
                ++page;
            ImGui::SameLine();
            ImGui::SetNextItemWidth(105);
            ImGui::InputScalar("##Page", ImGuiDataType_U64, &page);
            ImGui::SameLine();
            ImGui::Text("of %zu", last);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(95);
            ImGui::Combo("##Mode", &_mode, "Hex\0Float32\0Uint32\0");
            ImGui::SameLine();
            if (ImGui::Button("Buffer viewer"))
                viewBuffer = selected.name;
            const size_t offset = std::min<size_t>(page, last) * Snapshot::pageSize;
            if (selected.offset != offset)
            {
                selected.offset = offset;
                invalidate();
            }
        }

        void showBytes() const
        {
            ImGui::SeparatorText("Byte offset       Data");
            for (size_t i = 0; i < _snapshot->length; i += 16)
            {
                ImGui::TextColored({.46f, .84f, 1, 1}, "%08zX", selected.offset + i);
                ImGui::SameLine(92);
                std::string row;
                for (size_t j = i; j < std::min(i + 16, _snapshot->length);)
                {
                    if (!_mode || j + 4 > _snapshot->length)
                        row += std::format("{:02X} ", _snapshot->bytes[j++]);
                    else
                    {
                        uint32_t word;
                        std::memcpy(&word, _snapshot->bytes.data() + j, 4);
                        row += _mode == 1 ? std::format("{:12.5g} ", std::bit_cast<float>(word)) :
                                            std::format("{:11} ", word);
                        j += 4;
                    }
                }
                ImGui::TextUnformatted(row.c_str());
            }
        }

        Result<> upload(VkDevice device, const VkPhysicalDeviceMemoryProperties& memory,
                        VkCommandBuffer cmd, unsigned slot)
        {
            constexpr auto side = Snapshot::side;
            if (!_descriptor)
            {
                if (!_sampler)
                {
                    VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
                    info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
                    EX_TRY(checkResult(vkCreateSampler(device, &info, nullptr, &_sampler), "Inspector sampler"));
                }
                EX_TRY(_preview.emplace().init(device, memory, {side, side}, VK_FORMAT_R8G8B8A8_UNORM, 1,
                                              VK_SAMPLE_COUNT_1_BIT, 1, BarrierMode::Core));
                _descriptor = ImGui_ImplVulkan_AddTexture(_sampler, _preview->view,
                                                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                if (!_descriptor)
                    return fail(ErrorKind::Initialization, "Inspector descriptor allocation failed");
            }
            if (_uploads.size() <= slot)
                _uploads.resize(slot + 1);
            auto& stage = _uploads[slot];
            if (!stage)
            {
                auto status = stage.emplace().init(device, memory, side * side * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
                if (!status)
                {
                    stage.reset();
                    return status;
                }
            }

            const auto& snap = *_snapshot;
            const float gain = std::exp2(_gain);
            _rgba.resize(side * side);
            for (unsigned y = 0; y < snap.height; ++y)
                for (unsigned x = 0; x < snap.width; ++x)
                {
                    const auto p = snap.pixels[y * snap.width + x];
                    glm::vec3 rgb(p);
                    if (_channel == 5)
                        rgb = rgb * .5f + .5f;
                    else if (snap.scalar && _channel <= 1)
                        rgb = glm::vec3(_fit && snap.high > snap.low ? (p.r - snap.low) / (snap.high - snap.low) : p.r);
                    else if (_channel)
                        rgb = glm::vec3(p[_channel - 1]);
                    const auto byte = [gain](float c)
                    {
                        return unsigned(std::clamp(c * gain, 0.f, 1.f) * 255.f + .5f);
                    };
                    _rgba[y * side + x] = std::isfinite(rgb.r) && std::isfinite(rgb.g) && std::isfinite(rgb.b) ?
                        IM_COL32(byte(rgb.r), byte(rgb.g), byte(rgb.b), 255) : IM_COL32(255, 0, 255, 255);
                }
            EX_TRY(stage->write(_rgba.data(), _rgba.size() * 4));
            return _preview->upload(cmd, *stage);
        }

        void showImage() const
        {
            const auto& s = *_snapshot;
            auto available = ImGui::GetContentRegionAvail();
            const float scale = std::min(available.x / s.width, available.y / s.height);
            if (scale <= 0)
                return;
            const auto origin = ImGui::GetCursorScreenPos();
            const ImVec2 size{scale * s.width, scale * s.height};
            const float u = float(s.width) / Snapshot::side, v = float(s.height) / Snapshot::side;
            ImGui::Image(reinterpret_cast<ImTextureID>(_descriptor), size, {0, _flip ? v : 0}, {u, _flip ? 0 : v});
            if (ImGui::IsItemHovered())
            {
                const auto mouse = ImGui::GetMousePos();
                const unsigned x = std::min(s.width - 1, unsigned((mouse.x - origin.x) / scale));
                unsigned y = std::min(s.height - 1, unsigned((mouse.y - origin.y) / scale));
                if (_flip)
                    y = s.height - 1 - y;
                const auto p = s.pixels[y * s.width + x];
                ImGui::SetTooltip("Preview [%u, %u]\nRGBA  %.7g  %.7g  %.7g  %.7g", x, y, p.r, p.g, p.b, p.a);
            }
        }
    };
} // namespace Eugenix::Vulkan

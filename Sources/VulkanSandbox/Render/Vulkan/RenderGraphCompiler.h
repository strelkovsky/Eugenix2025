#pragma once

#include <algorithm>
#include <compare>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <set>
#include <vector>
#include "Result.h"

namespace Eugenix::Vulkan
{
    // A single queue, whole images and one writable image per draw or dispatch.
    // Version 0 imports an image. Versions after the first preserve the previous
    // contents (attachment LOAD or an in-place storage image update).
    template<class Operation>
    class RenderGraphCompiler
    {
      public:
        using Image = size_t;
        enum class Kind { Graphics, Compute };
        enum class Import { None, Sampled, Attachment };
        static constexpr size_t maxInputs = 6; // Fullscreen texture bindings.
        struct Version
        {
            Image image{};
            size_t number = 1;
            auto operator<=>(const Version&) const = default;
        };

        struct Pass
        {
            Operation op;
            Version output;
            std::vector<Version> inputs;
            bool checkpoint{};
            Kind kind = Kind::Graphics;
        };

        struct Step
        {
            Pass pass;
            std::vector<size_t> predecessors; // Indices in the compiled plan.
            std::vector<Image> sampleBefore, sampleAfter;

            bool compute() const { return pass.kind == Kind::Compute; }
            bool load() const { return !compute() && pass.output.number > 1; }
            bool updateStorage() const { return compute() && pass.output.number > 1; }
            VkImageLayout outputLayout() const
            {
                return compute() ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            }
        };

        struct Interval
        {
            size_t first = SIZE_MAX, last{};
            bool exported{};
        };

        struct Plan
        {
            std::vector<Image> sampleImports;
            std::vector<Step> steps;
            std::vector<Interval> intervals;
            size_t culled{}, edges{}, transitions{};
        };

        explicit RenderGraphCompiler(size_t images) : _imported(images) {}

        Result<> importImage(Image image, Import usage = Import::Sampled)
        {
            if (image >= _imported.size() || usage == Import::None || _imported[image] != Import::None)
                return fail(ErrorKind::Initialization, "Invalid graph import");
            _imported[image] = usage;
            return {};
        }

        void add(Pass pass) { _passes.push_back(std::move(pass)); }

        Result<Plan> compile(std::initializer_list<Image> exports) const
        {
            if (!exports.size())
                return fail(ErrorKind::Initialization, "Graph has no exports");

            std::map<Version, size_t> writers;
            std::vector<size_t> latest(_imported.size());
            for (size_t i = 0; i < _passes.size(); ++i)
            {
                const auto out = _passes[i].output;
                if (_passes[i].inputs.size() > maxInputs)
                    return fail(ErrorKind::Initialization, "Too many sampled inputs for a graph pass");
                if (out.image >= _imported.size() || _imported[out.image] != Import::None || !out.number)
                    return fail(ErrorKind::Initialization, "Invalid graph output or write to an import");
                if (!writers.emplace(out, i).second)
                    return fail(ErrorKind::Initialization, "Multiple writers for one image version");
                latest[out.image] = std::max(latest[out.image], out.number);
            }

            std::vector<std::set<size_t>> dependencies(_passes.size());
            for (size_t i = 0; i < _passes.size(); ++i)
            {
                const auto& pass = _passes[i];
                const auto out = pass.output;
                if (out.number > 1)
                {
                    const auto prev = writers.find({out.image, out.number - 1});
                    if (prev == writers.end())
                        return fail(ErrorKind::Initialization, "Missing prior image version for read-modify-write");
                    dependencies[i].insert(prev->second);
                }
                for (auto input : pass.inputs)
                {
                    if (input.image >= _imported.size() || input.image == out.image)
                        return fail(ErrorKind::Initialization, "Invalid input or attachment feedback loop");
                    if (!input.number && _imported[input.image] != Import::None)
                        continue;
                    const auto producer = writers.find(input);
                    if (producer == writers.end())
                        return fail(ErrorKind::Initialization, "Sampled image has no producer");
                    dependencies[i].insert(producer->second);
                }
            }

            // Follow data dependencies first. A dead consumer must not keep an old version live.
            Plan plan;
            plan.intervals.resize(_imported.size());
            std::vector<size_t> pending;
            for (Image image : exports)
            {
                if (image >= latest.size() || !latest[image])
                    return fail(ErrorKind::Initialization, "Missing graph export");
                plan.intervals[image].exported = true;
                pending.push_back(writers.at({image, latest[image]}));
            }
            std::set<size_t> live;
            while (!pending.empty())
            {
                const auto id = pending.back();
                pending.pop_back();
                if (live.insert(id).second)
                    pending.insert(pending.end(), dependencies[id].begin(), dependencies[id].end());
            }
            plan.culled = _passes.size() - live.size();

            // Finish all reads of a physical slot before the next pass updates it.
            for (auto id : live)
                for (auto input : _passes[id].inputs)
                {
                    const auto next = writers.find({input.image, input.number + 1});
                    if (next != writers.end() && live.contains(next->second))
                        dependencies[next->second].insert(id);
                }

            // Stable topological order keeps independent passes in declaration order.
            std::vector<size_t> order(_passes.size(), SIZE_MAX);
            std::set<Image> dirty;
            std::vector<size_t> written(_imported.size());
            while (!live.empty())
            {
                const auto ready = std::ranges::find_if(live, [&](size_t id)
                {
                    return std::ranges::all_of(dependencies[id], [&](size_t dep) { return order[dep] != SIZE_MAX; });
                });
                if (ready == live.end())
                    return fail(ErrorKind::Initialization, "Cyclic render graph dependencies");
                const size_t id = *ready, index = plan.steps.size();
                live.erase(ready);
                order[id] = index;
                auto& step = plan.steps.emplace_back();
                step.pass = _passes[id];
                for (size_t dep : dependencies[id])
                    step.predecessors.push_back(order[dep]);
                plan.edges += step.predecessors.size();

                const auto use = [&](Image image)
                {
                    auto& interval = plan.intervals[image];
                    interval.first = std::min(interval.first, index);
                    interval.last = index;
                };
                for (auto input : step.pass.inputs)
                {
                    use(input.image);
                    if (dirty.erase(input.image))
                        step.sampleBefore.push_back(input.image);
                }
                use(step.pass.output.image);
                dirty.insert(step.pass.output.image);
                written[step.pass.output.image] = step.pass.output.number;
                // Publish completed writes before timestamps and at graph exit. Keep an
                // in-place compute chain in GENERAL across a timestamp. Each dispatch
                // still emits its output barrier, even for GENERAL -> GENERAL.
                if (step.pass.checkpoint || live.empty())
                {
                    for (auto it = dirty.begin(); it != dirty.end();)
                    {
                        const auto image = *it;
                        const auto next = writers.find({image, written[image] + 1});
                        if (next != writers.end() && live.contains(next->second) &&
                            _passes[next->second].kind == Kind::Compute)
                            ++it;
                        else
                        {
                            step.sampleAfter.push_back(image);
                            it = dirty.erase(it);
                        }
                    }
                }
                plan.transitions += 1 + step.sampleBefore.size() + step.sampleAfter.size();
            }
            // The producer publishes imported attachments before its timestamp. Sampled
            // imports (including previous-frame histories) already have the required layout.
            for (Image i = 0; i < _imported.size(); ++i)
                if (_imported[i] == Import::Attachment && plan.intervals[i].first != SIZE_MAX)
                    plan.sampleImports.push_back(i);
            plan.transitions += plan.sampleImports.size();
            return plan;
        }

      private:
        std::vector<Import> _imported;
        std::vector<Pass> _passes;
    };
} // namespace Eugenix::Vulkan

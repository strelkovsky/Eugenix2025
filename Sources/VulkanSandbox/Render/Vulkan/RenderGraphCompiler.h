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
    // One graphics queue, whole images, one color attachment per pass.
    // IDs describe physical slots, not live Vulkan handles. Version 0 is an imported
    // sampled image, version 1 clears a target, later versions blend over the prior one.
    template<class Operation>
    class RenderGraphCompiler
    {
      public:
        using Image = size_t;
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
        };

        struct Step
        {
            Pass pass;
            std::vector<size_t> predecessors; // Indices in the compiled plan.
            std::vector<Image> sampleBefore, sampleAfter;
            bool load() const { return pass.output.number > 1; }
        };

        struct Interval
        {
            size_t first = SIZE_MAX, last{};
            bool exported{};
        };

        struct Plan
        {
            std::vector<Step> steps;
            std::vector<Interval> intervals;
            size_t culled{}, edges{}, transitions{};
        };

        explicit RenderGraphCompiler(size_t images) : _imported(images) {}

        Result<> importImage(Image image)
        {
            if (image >= _imported.size())
                return fail(ErrorKind::Initialization, "Invalid graph import");
            _imported[image] = true;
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
                    return fail(ErrorKind::Initialization, "Too many graph inputs for a fullscreen pass");
                if (out.image >= _imported.size() || _imported[out.image] || !out.number)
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
                        return fail(ErrorKind::Initialization, "Missing attachment contents for LOAD");
                    dependencies[i].insert(prev->second);
                }
                for (auto input : pass.inputs)
                {
                    if (input.image >= _imported.size() || input.image == out.image)
                        return fail(ErrorKind::Initialization, "Invalid input or attachment feedback loop");
                    if (!input.number && _imported[input.image])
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

            // Finish all reads of a physical slot before the next blend overwrites it.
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
                // A timestamp boundary ends a batch. Restore sampled layouts before leaving
                // the subgraph, including scratch targets that may be inspected later.
                if (step.pass.checkpoint || live.empty())
                {
                    step.sampleAfter.assign(dirty.begin(), dirty.end());
                    dirty.clear();
                }
                // The renderer transitions the color attachment even on a repeated write.
                plan.transitions += 1 + step.sampleBefore.size() + step.sampleAfter.size();
            }
            return plan;
        }

      private:
        std::vector<bool> _imported;
        std::vector<Pass> _passes;
    };
} // namespace Eugenix::Vulkan

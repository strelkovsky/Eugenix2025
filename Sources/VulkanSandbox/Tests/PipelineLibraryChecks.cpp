#include "App/Window.h"
#include "Render/Vertex.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/DebugUtils.h"
#include "Render/Vulkan/FrameSubmission.h"
#include "Render/Vulkan/Pipeline.h"
#include "Render/Vulkan/PipelineCache.h"
#include "Render/Vulkan/RenderPass.h"
#include <cstdio>

using namespace Eugenix::Vulkan;
namespace fs = std::filesystem;

#define CHECK(expression) \
    do { \
        if (!(expression)) { \
            std::fprintf(stderr, "Pipeline check failed at line %d: %s\n", __LINE__, #expression); \
            return false; \
        } \
    } while (false)

namespace
{
    struct Source final : ShaderSource
    {
        const fs::path& directory() const override { return binaries; }

        fs::path shaderPath(const std::string& stage, const fs::path& path) override
        {
            if (stage.ends_with(".frag") && ++fragments == reject)
                return path / "intentionally-missing.frag.spv";
            if (stage.ends_with(".frag") && !replacement.empty())
                return path / replacement;
            return path / (stage + ".spv");
        }

        fs::path binaries{TUTORIAL_SPV};
        fs::path replacement;
        unsigned fragments{}, reject{};
    };

    bool exercise(const VulkanDeviceInfo& vk, PipelineCache& cache, VkRenderPass pass,
                  VkPipelineLayout first, VkPipelineLayout second)
    {
        Source source;
        DebugUtils debug;
        FrameSubmission submission;
        CHECK(submission.initialize(vk, 2, debug));
        PipelineLibrary library(vk, cache, debug, source);
        cache.catalog.enabled = true;
        Pipelines::Program program;
        program.formats[0] = VK_FORMAT_B8G8R8A8_SRGB;
        program.vertex = "TriangleApp/main.vert";
        program.fragment = "TriangleApp/main.frag";
        program.vertexLayout.strides[0] = sizeof(Eugenix::Render::Vertex);
        for (auto a : Eugenix::Render::Vertex::getAttributeDescriptions())
            program.vertexLayout.attributes.push_back({a.location, 0, a.offset, a.binding, a.format});

        // A snapshot shares live modules until a changed stage is explicitly invalidated.
        {
            ShaderLibrary live(vk);
            const auto path = source.directory() / (program.vertex + ".spv");
            auto original = live.get(program.vertex, path, VK_SHADER_STAGE_VERTEX_BIT);
            CHECK(original);
            auto candidate = live;
            CHECK(candidate.get(program.vertex, path, VK_SHADER_STAGE_VERTEX_BIT).value_or(nullptr) == *original);
            CHECK(!candidate.get(program.vertex, path, VK_SHADER_STAGE_FRAGMENT_BIT));
            candidate.invalidate({program.vertex});
            auto replacement = candidate.get(program.vertex, path, VK_SHADER_STAGE_VERTEX_BIT);
            CHECK(replacement && *replacement != *original);
            CHECK(live.get(program.vertex, path, VK_SHADER_STAGE_VERTEX_BIT).value_or(nullptr) == *original);
        }

        // The extra attribute is present in the mesh but unused by this vertex shader.
        program.vertexLayout.attributes.push_back({7, 2, 0, 0});
        auto a = library.graphics(program, {first, pass});
        auto b = library.graphics(program, {second, pass});
        CHECK(a && b && **a != **b && cache.catalog.live().size() == 2);
        CHECK(library.graphics(program, {first, pass}).value_or(nullptr) == *a);
        CHECK(library.shaderCount() == 2);
        const auto record = cache.catalog.live().find(**a);
        CHECK(record != cache.catalog.live().end());
        CHECK(record->second.state.attributes.size() == 2);
        const auto& stages = record->second.stages;
        CHECK(stages.size() == 2 && stages.front().reflection.stage == VK_SHADER_STAGE_VERTEX_BIT);
        CHECK(stages.front().reflection.inputs.size() == 2);
        const auto oldA = **a, oldB = **b;
        CHECK(cache.stats().graphics.count == 2);

        auto skipped = library.reload(source.directory(), {"unrelated.vert"}, submission.lifetime());
        CHECK(skipped && *skipped == 0 && source.fragments == 2);
        // The first candidate has been created when the second module fails to load.
        source.reject = 4;
        auto failed = library.reload(source.directory(), {program.fragment}, submission.lifetime());
        CHECK(!failed && failed.error().kind == ErrorKind::Asset);
        CHECK(cache.stats().graphics.count == 3 && cache.catalog.live().size() == 2);
        CHECK(**a == oldA && **b == oldB);
        CHECK(cache.catalog.live().contains(oldA) && cache.catalog.live().contains(oldB));

        auto applied = library.reload(source.directory(), {program.vertex}, submission.lifetime());
        CHECK(applied && *applied == 2 && **a != oldA && **b != oldB);
        CHECK(cache.catalog.live().size() == 2 && !cache.catalog.live().contains(oldA));
        CHECK(!cache.catalog.live().contains(oldB) && cache.stats().graphics.count == 5);
        const auto liveA = **a, liveB = **b;
        source.replacement = "UBO/main_ubo_textured.frag.spv";
        auto mismatch = library.reload(source.directory(), {program.fragment}, submission.lifetime());
        CHECK(!mismatch && mismatch.error().kind == ErrorKind::InvalidState);
        CHECK(mismatch.error().message.contains("set 0 binding 1"));
        source.replacement = "TriangleApp/main.vert.spv";
        auto wrongStage = library.reload(source.directory(), {program.fragment}, submission.lifetime());
        CHECK(!wrongStage && wrongStage.error().kind == ErrorKind::Asset);
        CHECK(**a == liveA && **b == liveB && library.shaderCount() == 2);
        CHECK(cache.stats().graphics.count == 5 && cache.catalog.live().size() == 2);
        library.clear();
        library.clear();
        CHECK(library.shaderCount() == 0);
        CHECK(cache.catalog.live().empty());

        program.patch = "shape";
        CHECK(affected(program, {"shape.tese"}) && affected(program, {"shape.tesc"}));
        program.task = "group.task";
        CHECK(affected(program, {program.task}));
        std::puts("Pipeline library | layout keys, rollback, reload and release verified");
        return true;
    }

    bool run(const Eugenix::Window& window)
    {
        VulkanDeviceContext context;
        CHECK(context.initialize(window, {}, DeviceDiagnostics::Off));
        const auto& vk = context.info();
        PipelineCache cache;
        CHECK(cache.init(vk.device, vk.properties, false, vk.allocator));
        auto pass = DefaultRenderPass(vk.device, vk.allocator, VK_FORMAT_B8G8R8A8_SRGB);
        auto first = CreatePipelineLayout(vk.device, vk.allocator);
        auto second = CreatePipelineLayout(vk.device, vk.allocator);
        const bool ok = pass && first && second && exercise(vk, cache, *pass, *first, *second);
        if (second)
            vkDestroyPipelineLayout(vk.device, *second, vk.allocator);
        if (first)
            vkDestroyPipelineLayout(vk.device, *first, vk.allocator);
        if (pass)
            vkDestroyRenderPass(vk.device, *pass, vk.allocator);
        cache.destroy(false);
        return ok;
    }
}

int main()
{
    Eugenix::Window window;
    if (!window.Init({"Pipeline checks", 320, 240, true}))
        return 1;
    const bool success = run(window);
    window.Shutdown();
    return success ? 0 : 1;
}

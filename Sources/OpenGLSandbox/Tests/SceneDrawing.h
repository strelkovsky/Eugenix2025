#pragma once

#include "Render/OpenGL/Commands.h"
#include "Render/OpenGL/Buffer.h"
#include "Render/OpenGL/ShaderProgram.h"
#include "Engine/Render/RenderQueue.h"
#include "SandboxCommon/Scenes/Object.h"
#include "SandboxCommon/Scenes/SceneInstances.h"

#include <array>
#include <span>
#include <string_view>

namespace Eugenix::Tutorial
{
    inline void DrawTintedScene(Render::OpenGL::ShaderProgram& program,
                                std::span<const Sandbox::Scenes::Object> objects, uint32_t indexCount)
    {
        for (const auto& object : objects)
        {
            program.SetUniform("model", object.model);
            program.SetUniform("tint", object.color);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, indexCount,
                                                  Render::DataType::UInt);
        }
    }

    // The local instance buffer belongs to this lesson and is released before its GL context.
    inline void DrawQueue(Render::OpenGL::ShaderProgram& program, Render::RenderQueue& queue,
                          uint32_t indexCount, Render::RenderQueueStats& stats,
                          Render::OpenGL::Buffer& buffer, Sandbox::Scenes::InstanceLayout layout)
    {
        using namespace Sandbox::Scenes;
        stats.supportsInstancing = true;
        if (!buffer.NativeHandle())
        {
            buffer.Create();
            buffer.Storage({nullptr, instanceCapacity * sizeof(SceneInstance)}, GL_DYNAMIC_STORAGE_BIT);
        }
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, buffer.NativeHandle());
        auto batches = queue.Batches(stats);
        uint32_t packed = 0;
        if (stats.autoInstance)
        {
            // Upload the whole pass once. Rewriting the same range between draws can stall the GPU.
            std::array<SceneInstance, instanceCapacity> instances;
            for (const auto batch : batches)
            {
                if (batch.size() == 1)
                    continue;
                if (!PackInstances(batch, layout, std::span(instances).subspan(packed)))
                    break;
                packed += uint32_t(batch.size());
            }
            if (packed)
                buffer.Update({instances.data(), packed * sizeof(SceneInstance)});
        }

        uint32_t first = 0;
        for (const auto batch : batches)
        {
            const bool instanced = batch.size() > 1 && first < packed;
            program.SetUniform("useInstances", instanced);
            if (instanced)
            {
                const auto count = uint32_t(batch.size());
                Render::OpenGL::Commands::DrawIndexedInstanced(Render::PrimitiveType::Triangles, indexCount,
                                                               Render::DataType::UInt, count, first);
                ++stats.instancedDraws;
                stats.instancedItems += count;
                first += count;
                continue;
            }

            if (layout == InstanceLayout::PBR)
                program.SetUniform("directMetallic", PBRGrid()[batch.front().dataIndex].metallic);
            for (const auto& item : batch)
            {
                if (layout == InstanceLayout::PBR)
                {
                    program.SetUniform("model", item.model);
                    program.SetUniform("directRoughness", PBRGrid()[item.dataIndex].roughness);
                }
                else
                {
                    program.SetUniform("world", item.model);
                    program.SetUniform("tint", glm::vec3(item.color));
                }
                Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, indexCount,
                                                      Render::DataType::UInt);
            }
        }
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, 0);
    }

    inline constexpr std::string_view pbrVertex = R"glsl(
#version 460 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;

struct Instance { mat4 model; vec4 attributes; };
layout(std430, binding = 2) readonly buffer InstanceData { Instance instances[]; };
uniform bool useInstances;
uniform mat4 model;
uniform mat4 viewProjection;
uniform float directMetallic;
uniform float directRoughness;

out vec3 worldPosition;
out vec3 worldNormal;
flat out float metallic;
flat out float roughness;

void main()
{
    int index = gl_BaseInstance + gl_InstanceID;
    mat4 transform = useInstances ? instances[index].model : model;
    vec2 surface = useInstances ? instances[index].attributes.xy : vec2(directMetallic, directRoughness);
    metallic = surface.x;
    roughness = surface.y;
    vec4 world = transform * vec4(position, 1.0);
    worldPosition = world.xyz;
    worldNormal = transpose(inverse(mat3(transform))) * normal;
    gl_Position = viewProjection * world;
}
)glsl";

    inline void DrawHDRScene(Render::OpenGL::ShaderProgram& program,
                             std::span<const Sandbox::Scenes::Object> objects, uint32_t indexCount)
    {
        for (const auto& object : objects)
        {
            program.SetUniform("model", object.model);
            program.SetUniform("albedo", object.color);
            program.SetUniform("emissive", object.surface == Sandbox::Scenes::Surface::Emissive);
            Render::OpenGL::Commands::DrawIndexed(Render::PrimitiveType::Triangles, indexCount,
                                                  Render::DataType::UInt);
        }
    }
} // namespace Eugenix::Tutorial

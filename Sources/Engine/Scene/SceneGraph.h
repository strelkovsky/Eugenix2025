#pragma once

#include <glm/glm.hpp>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Eugenix::Scene
{
    // Parents are created first. A linear update visits each affected subtree in parent order.
    class SceneGraph
    {
      public:
        using Id = size_t;

        struct Node
        {
            std::string name;
            std::optional<Id> parent;
            glm::mat4 local, world{1.f};
            bool visible = true, worldVisible = true;
            bool dirty = true, changed{};
            uint64_t revision{};
        };

        [[nodiscard]] std::optional<Id> add(std::string name, std::optional<Id> parent,
                                            const glm::mat4& local)
        {
            if (parent && *parent >= _nodes.size())
                return std::nullopt;
            const auto id = _nodes.size();
            _nodes.push_back({std::move(name), parent, local});
            return id;
        }

        size_t size() const { return _nodes.size(); }
        const Node& operator[](Id index) const { return _nodes[index]; }

        void setLocal(Id index, const glm::mat4& local)
        {
            auto& node = _nodes[index];
            node.local = local;
            node.dirty = true;
        }

        void setVisible(Id index, bool visible)
        {
            auto& node = _nodes[index];
            node.dirty |= node.visible != visible;
            node.visible = visible;
        }

        size_t update()
        {
            size_t changed = 0;
            for (auto& node : _nodes)
            {
                const auto* parent = node.parent ? &_nodes[*node.parent] : nullptr;
                node.changed = node.dirty || (parent && parent->changed);
                if (!node.changed)
                    continue;

                node.world = parent ? parent->world * node.local : node.local;
                node.worldVisible = node.visible && (!parent || parent->worldVisible);
                node.dirty = false;
                ++node.revision;
                ++changed;
            }
            return changed;
        }

      private:
        std::vector<Node> _nodes;
    };
} // namespace Eugenix::Scene

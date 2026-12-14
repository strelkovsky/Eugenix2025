#pragma once

#include <algorithm>
#include <array>
#include <random>
#include <glm/glm.hpp>

namespace Eugenix::Sandbox::Games
{
    class Match2
    {
      public:
        static constexpr int columns = 13;
        static constexpr int rows = 4;
        static constexpr int count = columns * rows;
        static constexpr int pairCount = count / 2;
        static constexpr float cardScale = 130.0f;

        struct Card
        {
            int pair{};
            float progress{};
            bool removed{};

            float Angle() const
            {
                return glm::smoothstep(0.0f, 1.0f, progress) * glm::radians(180.0f);
            }
        };

        static glm::vec2 Center(int index)
        {
            return {(index % columns - 6) * 145.5f, (index / columns - 1.5f) * 212.0f};
        }

        void Deal(std::mt19937& random)
        {
            for (int i = 0; i < count; ++i)
                _cards[i] = {i / 2};
            std::shuffle(_cards.begin(), _cards.end(), random);
            std::uniform_real_distribution<float> channel(0, 1);
            for (auto& rgb : _colors)
                rgb = {channel(random), channel(random), channel(random)};
            Restart();
        }

        void Restart()
        {
            for (auto& card : _cards)
            {
                card.progress = 0.0f;
                card.removed = false;
            }
            _phase = Phase::Ready;
            _first = _current = -1;
            _pairs = 0;
        }

        bool Pick(int index)
        {
            if (Busy() || index < 0 || index >= count || _cards[index].removed || index == _first)
                return false;
            _current = index;
            _phase = Phase::Opening;
            return true;
        }

        void Update(float dt)
        {
            if (!Busy() || dt <= 0.0f)
                return;

            auto& next = _cards[_current];
            if (_phase == Phase::Closing)
            {
                _cards[_first].progress = next.progress = std::max(0.0f, next.progress - dt);
                if (next.progress == 0.0f)
                {
                    _first = _current = -1;
                    _phase = Phase::Ready;
                }
                return;
            }

            next.progress = std::min(1.0f, next.progress + dt);
            if (next.progress < 1.0f)
                return;
            if (_first < 0)
                _first = _current;
            else if (_cards[_first].pair == next.pair)
            {
                _cards[_first].removed = next.removed = true;
                _first = -1;
                ++_pairs;
            }
            else
            {
                _phase = Phase::Closing;
                return;
            }
            _current = -1;
            _phase = Phase::Ready;
        }

        bool Busy() const
        {
            return _phase != Phase::Ready;
        }
        int Pairs() const
        {
            return _pairs;
        }
        const auto& Cards() const
        {
            return _cards;
        }
        glm::vec3 Color(const Card& card) const
        {
            return card.progress > 0.5f ? _colors[card.pair] : glm::vec3(249 / 255.f, 122 / 255.f, 0);
        }

      private:
        enum class Phase
        {
            Ready,
            Opening,
            Closing
        };
        std::array<Card, count> _cards{};
        std::array<glm::vec3, pairCount> _colors{};
        Phase _phase{};
        int _first = -1;
        int _current = -1;
        int _pairs{};
    };
} // namespace Eugenix::Sandbox::Games

#pragma once

#include <algorithm>
#include <cmath>
#include <istream>
#include <vector>
#include <glm/glm.hpp>

namespace Eugenix::Sandbox::Games::Breakout
{
    constexpr float canvasWidth = 800.0f;
    constexpr float canvasHeight = 600.0f;
    constexpr float paddleY = 35.0f;
    constexpr float paddleHeight = 18.0f;
    constexpr float ballRadius = 10.0f;

    struct Brick
    {
        glm::vec2 position;
        glm::vec2 size;
        glm::vec3 color;
        bool alive{true};
        bool solid{};
    };

    struct Particle
    {
        glm::vec2 position;
        glm::vec2 velocity;
        float life{};
    };

    struct Powerup
    {
        glm::vec2 position;
        bool active{};
    };

    class Game
    {
      public:
        using Tone = void (*)(bool high);

        [[nodiscard]] bool Load(std::istream& input)
        {
            // Validate the entire board before replacing a running game.
            std::vector<Brick> bricks;
            for (int row = 0; row < 5; ++row)
            {
                for (int column = 0; column < 10; ++column)
                {
                    int tile = -1;
                    if (!(input >> tile) || tile < 0 || tile > 2)
                    {
                        return false;
                    }
                    if (tile == 0)
                        continue;
                    const bool solid = tile == 1;
                    const glm::vec3 color =
                        solid ? glm::vec3(0.6f)
                              : glm::vec3(0.28f + row * 0.13f, 0.3f + column * 0.05f, 0.65f);
                    bricks.push_back(
                        {{35.0f + column * 73.0f, 514.0f - row * 31.0f}, {68.0f, 25.0f}, color, true, solid});
                }
            }

            _bricks.swap(bricks);
            _particles.clear();
            _powerups.clear();
            _accumulator = 0.0f;
            _particleClock = 0.0f;
            _paddleX = 340.0f;
            _lives = 3;
            _wideTime = 0.0f;
            _gameOver = false;
            _won = false;
            _destroyed = 0;
            resetBall();
            return true;
        }

        void Launch()
        {
            if (!_gameOver && !_won)
                _stuck = false;
        }

        void Update(float deltaTime, float direction, bool particles, Tone tone = nullptr)
        {
            constexpr float fixedStep = 1.0f / 120.0f;
            _accumulator += std::clamp(deltaTime, 0.0f, 0.05f);
            while (_accumulator >= fixedStep)
            {
                step(fixedStep, direction, particles, tone);
                _accumulator -= fixedStep;
            }
        }

        const auto& Bricks() const
        {
            return _bricks;
        }
        const auto& Particles() const
        {
            return _particles;
        }
        const auto& Powerups() const
        {
            return _powerups;
        }
        glm::vec2 Ball() const
        {
            return _ball;
        }
        float PaddleX() const
        {
            return _paddleX;
        }
        float WideTime() const
        {
            return _wideTime;
        }
        int Lives() const
        {
            return _lives;
        }
        bool Won() const
        {
            return _won;
        }
        bool GameOver() const
        {
            return _gameOver;
        }

        float PaddleWidth() const
        {
            return _wideTime > 0.0f ? 180.0f : 120.0f;
        }

        int RemainingBricks() const
        {
            return int(std::count_if(_bricks.begin(), _bricks.end(),
                                     [](const auto& brick) { return brick.alive && !brick.solid; }));
        }

      private:
        void resetBall()
        {
            _ball = {_paddleX + PaddleWidth() * 0.5f, paddleY + paddleHeight + ballRadius};
            _velocity = {135.0f, 250.0f};
            _stuck = true;
        }

        void step(float dt, float direction, bool particles, Tone tone)
        {

            if (_gameOver || _won)
                return;
            _wideTime = std::max(0.0f, _wideTime - dt);
            _paddleX = std::clamp(_paddleX + direction * 420.0f * dt, 0.0f, canvasWidth - PaddleWidth());
            if (_stuck)
            {
                _ball = {_paddleX + PaddleWidth() * 0.5f, paddleY + paddleHeight + ballRadius};
            }
            else
            {
                _ball += _velocity * dt;
                if (_ball.x < ballRadius)
                {
                    _ball.x = ballRadius;
                    _velocity.x = std::abs(_velocity.x);
                }
                if (_ball.x > canvasWidth - ballRadius)
                {
                    _ball.x = canvasWidth - ballRadius;
                    _velocity.x = -std::abs(_velocity.x);
                }
                if (_ball.y > canvasHeight - ballRadius)
                {
                    _ball.y = canvasHeight - ballRadius;
                    _velocity.y = -std::abs(_velocity.y);
                }
                if (_ball.y < -ballRadius)
                {
                    if (--_lives == 0)
                        _gameOver = true;
                    resetBall();
                }
                collidePaddle(tone);
                collideBricks(tone);
                if (particles)
                {
                    _particleClock += dt;
                    if (_particleClock >= 0.025f)
                    {
                        _particleClock = 0.0f;
                        _particles.push_back({_ball, -_velocity * 0.08f, 0.5f});
                    }
                }
            }
            for (auto& particle : _particles)
            {
                particle.position += particle.velocity * dt;
                particle.life -= dt;
            }
            std::erase_if(_particles, [](const auto& particle) { return particle.life <= 0.0f; });
            for (auto& powerup : _powerups)
            {
                if (!powerup.active)
                    continue;
                powerup.position.y -= 90.0f * dt;
                if (powerup.position.y < -20.0f)
                    powerup.active = false;
                if (powerup.position.x + 26.0f >= _paddleX &&
                    powerup.position.x <= _paddleX + PaddleWidth() &&
                    powerup.position.y <= paddleY + paddleHeight && powerup.position.y + 14.0f >= paddleY)
                {
                    _wideTime = 10.0f;
                    powerup.active = false;
                    if (tone)
                        tone(true);
                }
            }
            _won = RemainingBricks() == 0;
        }

        void collidePaddle(Tone tone)
        {
            if (_stuck || _velocity.y >= 0.0f)
                return;
            const float top = paddleY + paddleHeight;
            if (_ball.y - ballRadius <= top && _ball.y >= paddleY && _ball.x >= _paddleX - ballRadius &&
                _ball.x <= _paddleX + PaddleWidth() + ballRadius)
            {
                const float relative = std::clamp(
                    (_ball.x - (_paddleX + PaddleWidth() * 0.5f)) / (PaddleWidth() * 0.5f), -1.0f, 1.0f);
                const float speed = glm::length(_velocity);
                _velocity = glm::normalize(glm::vec2(relative * 1.4f, 1.0f)) * speed;
                _ball.y = top + ballRadius;
                if (tone)
                    tone(false);
            }
        }

        void collideBricks(Tone tone)
        {
            for (auto& brick : _bricks)
            {
                if (!brick.alive)
                    continue;
                const glm::vec2 closest = glm::clamp(_ball, brick.position, brick.position + brick.size);
                const glm::vec2 delta = _ball - closest;
                const float distanceSquared = glm::dot(delta, delta);
                if (distanceSquared >= ballRadius * ballRadius)
                    continue;
                if (!brick.solid)
                {
                    brick.alive = false;
                    if (++_destroyed % 6 == 0)
                        _powerups.push_back({brick.position, true});
                }
                if (tone)
                    tone(!brick.solid);
                if (std::abs(delta.x) > std::abs(delta.y))
                {
                    _velocity.x = delta.x < 0.0f ? -std::abs(_velocity.x) : std::abs(_velocity.x);
                    _ball.x = closest.x + (delta.x < 0.0f ? -ballRadius : ballRadius);
                }
                else
                {
                    _velocity.y = delta.y < 0.0f ? -std::abs(_velocity.y) : std::abs(_velocity.y);
                    _ball.y = closest.y + (delta.y < 0.0f ? -ballRadius : ballRadius);
                }
                break;
            }
        }

        std::vector<Brick> _bricks;
        std::vector<Particle> _particles;
        std::vector<Powerup> _powerups;
        glm::vec2 _ball{};
        glm::vec2 _velocity{};
        float _paddleX{};
        float _accumulator{};
        float _particleClock{};
        float _wideTime{};
        int _lives{};
        int _destroyed{};
        bool _stuck{};
        bool _gameOver{};
        bool _won{};
    };
} // namespace Eugenix::Sandbox::Games::Breakout

#include "SandboxCommon/Games/Breakout.h"
#include "SandboxCommon/Games/Game.h"
#include "SandboxCommon/Games/Isometric.h"
#include "SandboxCommon/Games/Match2.h"
#include "SandboxCommon/Games/TicTacToe.h"
#include "SandboxCommon/Simulation/Compute.h"
#include "SandboxCommon/Simulation/Indirect.h"
#include "SandboxCommon/Simulation/Instancing.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    using namespace Eugenix::Sandbox;

    int failures{};
    void check(bool valid, const char* message)
    {
        if (!valid)
        {
            std::fprintf(stderr, "%s\n", message);
            ++failures;
        }
    }

    bool near(float a, float b)
    {
        return std::abs(a - b) < 1e-5f;
    }

    void checkGame()
    {
        using namespace Range;
        Game game;
        game.prepare(1.6f);
        const auto initial = game.count;
        auto aim = [&](vec3 p) { return glm::normalize(p-vec3(game.frame.eye)); };
        const auto plate = game.target(0);
        const auto center = game.trace(aim(plate));
        check(center.object >= 0 && game.frame.boxes[center.object].material() == Target &&
              center.normal.z == 1, "Nearest plate wins over back wall");
        check(game.trace(aim(plate+vec3(.62f,.62f,0))).object != center.object,
              "Ignore transparent corners of round plate");
        const auto clip = game.frame.vp * vec4(plate,1);
        check(glm::length(game.ray(vec2(clip)/clip.w,1.6f)-aim(plate)) < .0001f,
              "Cursor ray agrees with projection");
        game.fire(aim(plate));
        game.fire(aim(plate));
        check(game.hits == 1 && game.shots == 2 && game.score == 150, "One score per plate");
        game.prepare(1.6f);
        const auto mark = vec3(game.frame.boxes[initial].center);
        game.update(.1f);
        game.prepare(1.6f);
        check(glm::length((vec3(game.frame.boxes[initial].center)-mark)-(game.target(0)-plate)) < .0001f,
              "Impact follows moving plate");
        game.paused = true;
        const auto frozen = game.target(1);
        game.update(.1f, {1,1});
        game.fire(aim(frozen));
        check(game.target(1) == frozen && game.shots == 2, "Pause freezes movement and firing");
        game = {};
        game.prepare(1.6f);
        for (int i = 0; i < 80; ++i) game.fire({0,-1,0});
        game.prepare(1.6f);
        check(game.count == initial + 24 + 48 && game.hits == 0, "Bounded impact pools on misses");
        for (int i = 0; i < 8; ++i) game.update(.1f);
        game.prepare(1.6f);
        check(game.count == initial + 24, "Expired sparks stop drawing");
        game = {};
        for (int w = 1; w <= waves; ++w)
        {
            game.prepare(1.6f);
            check(game.wave == w, "Advance wave");
            for (int i = 0; i < lanes; ++i) game.fire(aim(game.target(i)));
            game.fire({0,-1,0});
            for (int i = 0; i < 11; ++i) game.update(.1f);
        }
        check(game.finished && game.shots == 15 && game.score == 2250, "Perfect game and locked result");
    }

    void checkBoard()
    {
        using Board = Games::TicTacToe;
        Board game;
        check(!game.Play(-1) && !game.Play(Board::count), "Board bounds");
        check(game.Play(0) && !game.Play(0) && game.Turn() == Board::Piece::O, "Occupied cell");
        for (int i : {3, 1, 4, 2})
            check(game.Play(i), "Row move");
        check(game.Finished() && game.Winner() == Board::Piece::X && !game.Play(8), "Row win locks board");

        game.Reset();
        for (int i : {1, 2, 3, 4, 5, 6})
            check(game.Play(i), "Diagonal move");
        check(game.Winner() == Board::Piece::O, "O wins on second diagonal");

        game.Reset();
        for (int i : {0, 1, 3, 4, 6})
            check(game.Play(i), "Column move");
        check(game.Winner() == Board::Piece::X, "Column win");

        game.Reset();
        for (int i : {0, 1, 2, 4, 3, 5, 7, 6, 8})
            check(game.Play(i), "Draw move");
        check(game.Finished() && game.Winner() == Board::Piece::Empty, "Full board draw");
        check(Board::Center(0) == glm::vec2(-1.5f, 1.5f) && Board::Center(8) == glm::vec2(1.5f, -1.5f),
              "Cell order");
    }

    void checkCards()
    {
        using Game = Games::Match2;
        Game game;
        std::mt19937 rng(2026);
        game.Deal(rng);
        const auto initial = game.Cards();
        std::array<int, Game::pairCount> counts{};
        for (const auto& card : initial)
            ++counts[card.pair];
        for (int count : counts)
            check(count == 2, "Two cards per pair");

        check(!game.Pick(-1) && !game.Pick(Game::count), "Card bounds");
        check(game.Pick(0) && !game.Pick(1), "Locked during opening");
        game.Update(0.5f);
        check(near(game.Cards()[0].Angle(), glm::radians(90.0f)), "Half turn");
        game.Update(0.5f);
        check(!game.Pick(0), "Cannot match a card to itself");
        const int other = initial[0].pair == initial[1].pair ? 2 : 1;
        check(game.Pick(other), "Different pair");
        game.Update(1.0f);
        check(game.Busy() && !game.Pick(3), "Locked while closing");
        game.Update(1.0f);
        check(!game.Busy() && game.Cards()[0].progress == 0 && game.Cards()[other].progress == 0,
              "Both mismatched cards close");

        for (int pair = 0; pair < Game::pairCount; ++pair)
        {
            for (int i = 0; i < Game::count; ++i)
            {
                if (initial[i].pair != pair)
                    continue;
                check(game.Pick(i), "Select pair");
                game.Update(1.0f);
            }
            check(game.Pairs() == pair + 1, "Resolved pair count");
        }
        check(!game.Pick(0), "Removed card");
        game.Restart();
        for (int i = 0; i < Game::count; ++i)
            check(game.Cards()[i].pair == initial[i].pair && !game.Cards()[i].removed,
                  "Restart keeps layout");
        game.Pick(0);
        game.Deal(rng);
        check(game.Pairs() == 0 && !game.Busy() && game.Pick(0), "Deal during animation");
    }

    void checkMap()
    {
        Games::IsometricMap a, b;
        a.Generate(32, 16, 2026);
        b.Generate(32, 16, 2026);
        check(a.tiles.size() == 36 && a.tiles.front().position == glm::vec2(0) &&
                  a.tiles[5].position == glm::vec2(160, -80) && a.tiles.back().position == glm::vec2(320, 0),
              "Isometric grid");
        for (size_t i = 0; i < a.tiles.size(); ++i)
            check(a.tiles[i].terrain == b.tiles[i].terrain, "Reproducible map");
    }

    int hits{};
    void recordTone(bool high)
    {
        if (high)
            ++hits;
    }

    void checkBreakout()
    {
        Games::Breakout::Game game;
        for (int i = 1; i <= 3; ++i)
        {
            std::ifstream input(std::string(LEVEL_DIR) + "/level" + std::to_string(i) + ".txt");
            check(game.Load(input) && game.RemainingBricks() > 0, "Shipped Breakout level");
        }

        // The default launch reaches the bottom row at column seven.
        std::string level;
        for (int i = 0; i < 50; ++i)
            level += i == 47 ? "2 " : "0 ";
        std::istringstream input(level);
        check(game.Load(input) && game.Lives() == 3 && game.RemainingBricks() == 1, "New level");
        const auto start = game.Ball();
        std::istringstream shortBoard("1 2"), badTile("3 " + level);
        check(!game.Load(shortBoard) && !game.Load(badTile) && game.RemainingBricks() == 1 &&
                  game.Ball() == start,
              "Invalid level preserves active game");
        game.Launch();
        for (int i = 0; i < 200 && !game.Won(); ++i)
            game.Update(1.0f / 120.0f, 0, true, recordTone);
        check(game.Won() && hits == 1 && !game.Particles().empty(), "Brick collision, tone and victory");

        // A solid tile reflects the ball. A distant breakable tile keeps the level active.
        level.replace(0, 1, "2");
        level.replace(47 * 2, 1, "1");
        std::istringstream second(level);
        check(game.Load(second) && !game.Won() && game.Particles().empty(), "Reset after victory");
        for (int life = 3; life > 0; --life)
        {
            game.Launch();
            for (int frame = 0; frame < 600 && game.Lives() == life; ++frame)
                game.Update(1.0f / 120.0f, 0, false);
            check(game.Lives() == life - 1 && game.RemainingBricks() == 1, "Solid bounce and lost life");
        }
        check(game.GameOver() && !game.Won(), "Game over");
    }

    void checkInstances()
    {
        using namespace Simulation;
        std::vector<glm::mat4> matrices;
        Instancing::UpdateGrid(matrices, 3, 0);
        check(matrices.size() == 9 && near(matrices[4][3].x, 0) && near(matrices[4][3].z, 0), "Grid center");
        Instancing::UpdateGrid(matrices, 99, 1);
        check(matrices.size() == 900, "Grid respects buffer capacity");
        const auto field = Instancing::MakeAsteroidField();
        check(field.matrices.size() == 10000 && field.planet.size() == 187 && field.rock.size() == 187 &&
                  field.indices.size() == 960,
              "Asteroid field");
        for (const auto& model : field.matrices)
        {
            const float radius = glm::length(glm::vec2(model[3].x, model[3].z));
            check(radius >= 7.79f && radius <= 12.21f && std::abs(model[3].y) <= 0.9f, "Orbital band");
        }

        Indirect::DrawBatch batch;
        batch.Build({0, 13, 23}, 0.0f, Indirect::maxDraws);
        for (const auto& cmd : batch.commands)
        {
            check(cmd.firstIndex + cmd.count <= Indirect::indices.size(), "Indirect index range");
            for (uint32_t i = 0; i < cmd.count; ++i)
                check(Indirect::indices[cmd.firstIndex + i] + cmd.baseVertex < Indirect::vertices.size(),
                      "Indirect vertex range");
        }
        check(near(Indirect::ObjectAt(0, 0.0f).model[3].x, -8.1f) &&
                  near(Indirect::ObjectAt(99, 0.0f).model[3].z, 8.1f),
              "Indirect layout");
        check(near(Indirect::ObjectAt(0, 1.0f).model[3].y, 0.25f * std::sin(0.7f)), "Indirect motion");
    }

    void checkCompute()
    {
        using namespace Simulation;
        StepClock clock(0.125f, 4);
        clock.Accumulate(0.0625f, false);
        check(clock.Consume() == 0, "Fractional time");
        clock.Accumulate(0.0625f, false);
        check(clock.Consume() == 1, "Accumulate fractional steps");
        clock.Accumulate(1.0f, false);
        check(clock.Consume() == 4 && clock.Consume() == 0, "Limit catch-up");
        clock.Accumulate(0.25f, false);
        clock.Accumulate(0.25f, true);
        check(clock.Consume() == 0, "Pause clears pending steps");

        const auto cloth = Cloth::MakeCloth();
        const auto indices = Cloth::MakeIndices();
        check(cloth.positions.size() == 1024 && cloth.velocities.size() == 1024 &&
                  indices.size() == 31 * 31 * 6 && *std::max_element(indices.begin(), indices.end()) == 1023,
              "Cloth grid");
        check(near(cloth.positions.front().x, -2.25f) && near(cloth.positions.back().x, 2.25f),
              "Cloth width");
        const auto particles = Particles::MakeParticles();
        check(particles.positions.size() == 65536 && particles.velocities.size() == 65536 &&
                  particles.velocities[0].w == 0 && particles.positions[0].w == 1,
              "Particle buffers");
        check(Particles::Attractor(0) == glm::vec3(4, 0, 0), "Attractor");
    }
} // namespace

int main()
{
    checkGame();
    checkBoard();
    checkCards();
    checkMap();
    checkBreakout();
    checkInstances();
    checkCompute();
    return failures == 0 ? 0 : 1;
}

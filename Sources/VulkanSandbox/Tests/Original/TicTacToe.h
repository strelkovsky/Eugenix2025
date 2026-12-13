#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Models.h"

namespace Eugenix::Vulkan::Tutorial::Original
{
    class TicTacToeApp final : public RasterLesson
    {
      public:
        TicTacToeApp(const char* title, int frames) : RasterLesson(title, frames) {}

      private:
        IndexedMesh grid, cross, ring;
        Buffer* cameraBuffer{};
        Pass<ObjectData> program{solid()};
        std::array<char, 9> board{};
        char turn = 'X', winner{};
        bool editor{};

        Result<> prepareSample() override
        {
            encodedOutput = true;
            clearColor(109 / 255.f, 225 / 255.f, 210 / 255.f, 1);
            EX_ASSIGN(cameraBuffer, frameStorage(sizeof(CameraData)));
            std::vector<Geometry> shapes;
            EX_ASSIGN(shapes, loadShapes("Models/tictactoe/grid.obj", 1));
            EX_TRY(grid.init(upload(shapes[0].vertices), upload(shapes[0].indices)));
            EX_ASSIGN(shapes, loadShapes("Models/tictactoe/grid_pieces.obj", 2));
            EX_TRY(cross.init(upload(shapes[0].vertices), upload(shapes[0].indices)));
            EX_TRY(ring.init(upload(shapes[1].vertices), upload(shapes[1].indices)));
            return {};
        }

        static vec2 center(int i)
        {
            return vec2(i % 3 - 1, 1 - i / 3) * 1.5f;
        }

        void play(int i)
        {
            if (winner || board[i])
                return;
            board[i] = turn;
            constexpr int lines[][3] = {{0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6},
                                        {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6}};
            for (const auto& line : lines)
                if (board[line[0]] == turn && board[line[1]] == turn && board[line[2]] == turn)
                {
                    winner = turn;
                    return;
                }
            if (std::find(board.begin(), board.end(), char{}) == board.end())
                winner = '-';
            turn = turn == 'X' ? 'O' : 'X';
        }

        void update(float) override
        {
            const auto& io = ImGui::GetIO();
            if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
            {
                board.fill(0);
                winner = 0;
                turn = 'X';
            }
            if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
                editor = !editor;

            // Project the board's unit hit boxes onto the same plane used for drawing.
            const vec2 size(io.DisplaySize.x, io.DisplaySize.y);
            const float pixelsPerUnit = size.y / (2 * distanceToBoard * std::tan(radians(fov / 2)));
            for (int i = 0; i < 9; ++i)
            {
                const vec2 p = size * .5f + center(i) * vec2(pixelsPerUnit, -pixelsPerUnit);
                const float halfSize = .5f * pixelsPerUnit;
                if (editor)
                    ImGui::GetBackgroundDrawList()->AddRect({p.x - halfSize, p.y - halfSize},
                                                            {p.x + halfSize, p.y + halfSize},
                                                            IM_COL32(0, 100, 85, 255));
                if (!io.WantCaptureMouse && ImGui::IsMouseClicked(0) &&
                    std::abs(io.MousePos.x - p.x) <= halfSize && std::abs(io.MousePos.y - p.y) <= halfSize)
                    play(i);
            }
            std::string text = winner == '-' ? "Draw"
                               : winner      ? std::string(1, winner) + " wins"
                                             : "Turn: " + std::string(1, turn);
            text += "    Space: restart    Tab: hit boxes";
            ImGui::GetForegroundDrawList()->AddText({12, 12}, IM_COL32(0, 65, 58, 255), text.c_str());
        }

        static constexpr float distanceToBoard = 4.f, fov = 60.f;

        Result<> drawPiece(const IndexedMesh& shape, vec2 position, vec3 rgb)
        {
            program.params.model = translate(mat4(1), vec3(position, 0));
            program.params.albedo = vec4(rgb / 255.f, 1);
            select(shape.mesh);
            return indexed(shape.count);
        }

        Result<> drawSample() override
        {
            CameraData data{translate(mat4(1), vec3(0, 0, -distanceToBoard)),
                            glm::perspectiveRH(radians(fov), float(width()) / height(), .1f, 100.f)};
            EX_TRY(cameraBuffer->write(&data, sizeof(data)));
            bindings.camera = cameraBuffer;
            start();
            use(program);
            EX_TRY(drawPiece(grid, vec2(0), {255, 169, 85}));
            for (int i = 0; i < 9; ++i)
            {
                if (board[i] == 'X')
                    EX_TRY(drawPiece(cross, center(i), {255, 214, 58}));
                else if (board[i] == 'O')
                    EX_TRY(drawPiece(ring, center(i), {247, 90, 90}));
            }
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original

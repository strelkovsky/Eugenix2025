#pragma once

#include "../Tutorials/RasterLesson.h"
#include "Models.h"
#include "SandboxCommon/Games/TicTacToe.h"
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
        using Board = Sandbox::Games::TicTacToe;
        Board game;
        bool editor{};

        Status prepareSample() override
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

        void update(float) override
        {
            const auto& io = ImGui::GetIO();
            if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
                game.Reset();
            if (ImGui::IsKeyPressed(ImGuiKey_Tab, false))
                editor = !editor;

            // Project the board's unit hit boxes onto the same plane used for drawing.
            const vec2 size(io.DisplaySize.x, io.DisplaySize.y);
            const float pixelsPerUnit = size.y / (2 * distanceToBoard * std::tan(radians(fov / 2)));
            for (int i = 0; i < Board::count; ++i)
            {
                const vec2 p = size * .5f + Board::Center(i) * vec2(pixelsPerUnit, -pixelsPerUnit);
                const float halfSize = .5f * pixelsPerUnit;
                if (editor)
                    ImGui::GetBackgroundDrawList()->AddRect({p.x - halfSize, p.y - halfSize},
                                                            {p.x + halfSize, p.y + halfSize},
                                                            IM_COL32(0, 100, 85, 255));
                if (!io.WantCaptureMouse && ImGui::IsMouseClicked(0) &&
                    std::abs(io.MousePos.x - p.x) <= halfSize && std::abs(io.MousePos.y - p.y) <= halfSize)
                    game.Play(i);
            }
            std::string text;
            if (game.Winner() != Board::Piece::Empty)
                text = game.Winner() == Board::Piece::X ? "X wins" : "O wins";
            else if (game.Finished())
                text = "Draw";
            else
                text = game.Turn() == Board::Piece::X ? "Turn: X" : "Turn: O";
            text += "    Space: restart    Tab: hit boxes";
            ImGui::GetForegroundDrawList()->AddText({12, 12}, IM_COL32(0, 65, 58, 255), text.c_str());
        }

        static constexpr float distanceToBoard = 4.f, fov = 60.f;

        Status drawPiece(const IndexedMesh& shape, vec2 position, vec3 rgb)
        {
            program.params.model = translate(mat4(1), vec3(position, 0));
            program.params.albedo = vec4(rgb / 255.f, 1);
            select(shape.mesh);
            return indexed(shape.count);
        }

        Status drawSample() override
        {
            CameraData data{translate(mat4(1), vec3(0, 0, -distanceToBoard)),
                            glm::perspectiveRH(radians(fov), float(width()) / height(), .1f, 100.f)};
            EX_TRY(cameraBuffer->write(&data, sizeof(data)));
            bindings.camera = cameraBuffer;
            EX_TRY(start());
            use(program);
            EX_TRY(drawPiece(grid, vec2(0), {255, 169, 85}));
            for (int i = 0; i < Board::count; ++i)
            {
                if (game.Board()[i] == Board::Piece::X)
                    EX_TRY(drawPiece(cross, Board::Center(i), {255, 214, 58}));
                else if (game.Board()[i] == Board::Piece::O)
                    EX_TRY(drawPiece(ring, Board::Center(i), {247, 90, 90}));
            }
            end();
            return {};
        }
    };
} // namespace Eugenix::Vulkan::Tutorial::Original

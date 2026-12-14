#pragma once

#include <array>
#include <glm/vec2.hpp>

namespace Eugenix::Sandbox::Games
{
    class TicTacToe
    {
      public:
        enum class Piece
        {
            Empty,
            X,
            O
        };
        static constexpr int side = 3;
        static constexpr int count = side * side;

        static glm::vec2 Center(int index)
        {
            return glm::vec2(index % side - 1, 1 - index / side) * 1.5f;
        }

        void Reset()
        {
            _board.fill(Piece::Empty);
            _turn = Piece::X;
            _winner = Piece::Empty;
            _moves = 0;
        }

        bool Play(int index)
        {
            if (Finished() || index < 0 || index >= count || _board[index] != Piece::Empty)
                return false;

            _board[index] = _turn;
            ++_moves;
            constexpr int lines[][3] = {{0, 1, 2}, {3, 4, 5}, {6, 7, 8}, {0, 3, 6},
                                        {1, 4, 7}, {2, 5, 8}, {0, 4, 8}, {2, 4, 6}};
            for (const auto& line : lines)
            {
                if (_board[line[0]] == _turn && _board[line[1]] == _turn && _board[line[2]] == _turn)
                {
                    _winner = _turn;
                    return true;
                }
            }
            _turn = _turn == Piece::X ? Piece::O : Piece::X;
            return true;
        }

        bool Finished() const
        {
            return _winner != Piece::Empty || _moves == count;
        }
        Piece Winner() const
        {
            return _winner;
        }
        Piece Turn() const
        {
            return _turn;
        }
        const auto& Board() const
        {
            return _board;
        }

      private:
        std::array<Piece, count> _board{};
        Piece _turn = Piece::X;
        Piece _winner{};
        int _moves{};
    };
} // namespace Eugenix::Sandbox::Games

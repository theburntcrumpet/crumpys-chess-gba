/**
 * chess_rules.h
 *
 * Crumpy's Chess: strict legal-move generation on top of the MicroChess board.
 *
 * MicroChess only scores "leaves own king in check" as a bad move and lets
 * kings castle through check, so the front-end uses this module to decide what
 * the player may do, what the AI is allowed to pick at the root, and when the
 * game is over.
 */
#ifndef CHESS_RULES_H
#define CHESS_RULES_H

#include <stdint.h>

namespace rules
{
    struct move
    {
        int8_t from;
        int8_t to;
    };

    constexpr int max_moves = 256;

    struct move_list
    {
        move moves[max_moves];
        int count = 0;

        bool contains(int from, int to) const;
    };

    enum class outcome : uint8_t
    {
        playing,
        checkmate,              // side to move is mated
        stalemate,
        insufficient_material,
        repetition
    };

    // All legal moves for the side to move in the current engine position.
    void legal_moves(move_list& list);

    // Is the side to move currently in check?
    bool in_check();

    // King square for a side (-1 if missing).
    int king_square(int side);

    outcome evaluate_position(const move_list& legal);
}

#endif

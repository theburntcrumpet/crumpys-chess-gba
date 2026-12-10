/**
 * mc_engine.h
 *
 * Crumpy's Chess: small front-end API around the MicroChess engine.
 *
 * Squares are engine indices 0..63: index = col + row * 8, where row 0 is
 * rank 8 (Black's back rank) and col 0 is the a-file. White moves "up"
 * (towards row 0).
 */
#ifndef MC_ENGINE_H
#define MC_ENGINE_H

#include <stdint.h>

namespace mc
{
    enum piece_type : uint8_t { EMPTY = 0, PAWN, KNIGHT, BISHOP, ROOK, QUEEN, KING };
    enum side_type : uint8_t { BLACK = 0, WHITE = 1 };

    struct search_settings
    {
        uint8_t max_ply;          // nominal search depth
        uint8_t max_max_ply;      // absolute depth cap
        uint8_t quiescent_ply;    // extra depth allowed after captures
        uint8_t random_skip;      // % chance to skip deeper plies (makes it weaker)
        uint8_t mistakes;         // % chance to misjudge a move (makes it weaker)
        uint32_t time_limit_ms;   // per-move budget (plies 0-1 always complete)
    };

    struct move_result
    {
        bool capture = false;
        bool castle = false;
        bool en_passant = false;
        bool promotion = false;
        bool repetition = false;  // this move repeated the position three times
    };

    // Piece queries (on the engine board)
    struct square_info
    {
        uint8_t type;   // piece_type
        uint8_t side;   // side_type
        bool moved;
    };

    void new_game(uint32_t seed);

    square_info square(int index);

    int side_to_move();         // side_type
    int move_number();          // plies played
    int last_from();            // -1 if none
    int last_to();              // -1 if none

    // Ask the engine for a move for the side to move. 'allowed' filters the
    // root moves (pass the legal-move test). Returns false if the engine did not
    // come up with an allowed move (caller should fall back to any legal move).
    bool think(const search_settings& settings, bool (*allowed)(int from, int to), int& from, int& to);

    // Play a move for the side to move (must be legal; promotion is to a queen).
    move_result apply_move(int from, int to);

    // Positions evaluated during the last think() (for tuning)
    uint32_t last_think_nodes();

    // Raw save/restore of the complete engine state (for undo).
    constexpr int state_size = 512;
    struct state_blob { alignas(4) uint8_t data[state_size]; };
    void save_state(state_blob& blob);
    void load_state(const state_blob& blob);
}

#endif

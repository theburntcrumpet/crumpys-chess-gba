/*
 * ai_engine.h
 *
 * Crumpy's Chess: the mcu-max engine (src/mcumax, MIT, based on micro-Max by
 * H.G. Muller) used as the CPU player.
 *
 * MicroChess (mc::) still holds the game: board, history and undo. mcu-max
 * keeps its own copy of the position, fed every move played, so its hash
 * table remembers the game history (it avoids repetitions with it). After an
 * undo it is resynchronised from the MicroChess board with a FEN string.
 */
#ifndef AI_ENGINE_H
#define AI_ENGINE_H

#include <stdint.h>

namespace ai
{
    struct search_settings
    {
        uint32_t node_max;      // strength: no new iteration starts past this many nodes
        uint32_t node_hard_max; // time cap: stop here and play the last completed iteration's move
        uint8_t depth_max;      // recursion cap in plies
        uint8_t blunder_pct;   // % chance to play a random legal move instead (easiest levels)
    };

    // Starting position
    void new_game();

    // Tell the engine about a move just applied with mc::apply_move()
    void moved(int from, int to);

    // Rebuild the engine position from the MicroChess board (after undo)
    void resync();

    // Picks a move for the side to move; 'allowed' is the strict legality
    // check. Returns false if no move was found.
    bool think(const search_settings& settings, bool (*allowed)(int from, int to), int& from, int& to);

    // Called every few hundred nodes while searching (to animate the UI)
    void set_poll(void (*poll)());

    // Nodes searched by the last think() (for tuning)
    uint32_t last_think_nodes();
}

#endif

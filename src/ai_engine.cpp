/*
 * ai_engine.cpp
 *
 * Crumpy's Chess: wrapper around mcu-max. See ai_engine.h.
 */
#include "ai_engine.h"

#include "mc_engine.h"
#include "mcu-max.h"

extern uint32_t mc_platform_rand();

namespace ai
{

namespace
{
    void (*g_poll)() = nullptr;
    uint32_t g_nodes = 0;
    uint32_t g_poll_counter = 0;
    uint32_t g_hard_max = 0;   // 0: no cap
    bool g_searching = false;  // only poll during think(), not while playing moves

    // MicroChess squares: row * 8 + file, row 0 = rank 8. mcu-max: 0x88 with
    // row 0 = rank 8. Same rows, so only the stride differs.
    mcumax_square to_mcumax(int index)
    {
        return mcumax_square(((index >> 3) << 4) | (index & 7));
    }

    int from_mcumax(mcumax_square square)
    {
        return ((square >> 4) << 3) | (square & 7);
    }

    void node_callback(void*)
    {
        ++g_nodes;

        if(g_hard_max && g_nodes >= g_hard_max)
        {
            mcumax_stop_search();
        }

        // about every 100ms on the GBA
        if(g_searching && g_poll && (++g_poll_counter & 127) == 0)
        {
            g_poll();
        }
    }

    char fen_letter(const mc::square_info& info)
    {
        static constexpr char letters[] = " pnbrqk";
        char c = letters[info.type];
        return info.side == mc::WHITE ? char(c - 'a' + 'A') : c;
    }

    bool unmoved(int index, uint8_t type, uint8_t side)
    {
        mc::square_info info = mc::square(index);
        return info.type == type && info.side == side && ! info.moved;
    }

    // FEN of the MicroChess position (clocks are ignored by mcu-max)
    void build_fen(char* fen)
    {
        char* out = fen;

        for(int row = 0; row < 8; ++row)
        {
            int empty = 0;

            for(int file = 0; file < 8; ++file)
            {
                mc::square_info info = mc::square(row * 8 + file);

                if(info.type == mc::EMPTY)
                {
                    ++empty;
                }
                else
                {
                    if(empty)
                    {
                        *out++ = char('0' + empty);
                        empty = 0;
                    }

                    *out++ = fen_letter(info);
                }
            }

            if(empty)
            {
                *out++ = char('0' + empty);
            }

            if(row < 7)
            {
                *out++ = '/';
            }
        }

        *out++ = ' ';
        *out++ = mc::side_to_move() == mc::WHITE ? 'w' : 'b';
        *out++ = ' ';

        char* castling = out;

        if(unmoved(60, mc::KING, mc::WHITE))
        {
            if(unmoved(63, mc::ROOK, mc::WHITE)) { *out++ = 'K'; }
            if(unmoved(56, mc::ROOK, mc::WHITE)) { *out++ = 'Q'; }
        }

        if(unmoved(4, mc::KING, mc::BLACK))
        {
            if(unmoved(7, mc::ROOK, mc::BLACK)) { *out++ = 'k'; }
            if(unmoved(0, mc::ROOK, mc::BLACK)) { *out++ = 'q'; }
        }

        if(out == castling)
        {
            *out++ = '-';
        }

        *out++ = ' ';

        // En passant target: the square a pawn just skipped
        int from = mc::last_from();
        int to = mc::last_to();

        if(from >= 0 && to >= 0 && mc::square(to).type == mc::PAWN && (from - to == 16 || to - from == 16))
        {
            int skipped = (from + to) / 2;
            *out++ = char('a' + (skipped & 7));
            *out++ = char('0' + 8 - (skipped >> 3));
        }
        else
        {
            *out++ = '-';
        }

        *out++ = ' ';
        *out++ = '0';
        *out++ = ' ';
        *out++ = '1';
        *out = 0;
    }
}

void new_game()
{
    mcumax_init();
    mcumax_set_callback(node_callback, nullptr);
}

void moved(int from, int to)
{
    if(! mcumax_play_move(mcumax_move{ to_mcumax(from), to_mcumax(to) }))
    {
        // The engines disagree about this move: start again from the board
        resync();
    }
}

void resync()
{
    char fen[MCUMAX_FEN_SIZE + 8];
    build_fen(fen);
    mcumax_set_fen_position(fen);
    mcumax_set_callback(node_callback, nullptr);
}

bool think(const search_settings& settings, bool (*allowed)(int, int), int& from, int& to)
{
    g_nodes = 0;

    if(settings.blunder_pct && mc_platform_rand() % 100 < settings.blunder_pct)
    {
        mcumax_move moves[128];
        uint32_t count = mcumax_search_valid_moves(moves, 128);

        if(count > 128)
        {
            count = 128;
        }

        if(count)
        {
            const mcumax_move& move = moves[mc_platform_rand() % count];
            from = from_mcumax(move.from);
            to = from_mcumax(move.to);

            if(! allowed || allowed(from, to))
            {
                return true;
            }
        }
    }

    g_nodes = 0;
    g_hard_max = settings.node_hard_max;
    g_searching = true;
    mcumax_move move = mcumax_search_best_move(settings.node_max, settings.depth_max);
    g_searching = false;
    g_hard_max = 0;

    if(move.from == MCUMAX_SQUARE_INVALID || move.to == MCUMAX_SQUARE_INVALID)
    {
        return false;
    }

    from = from_mcumax(move.from);
    to = from_mcumax(move.to);
    return ! allowed || allowed(from, to);
}

void set_poll(void (*poll)())
{
    g_poll = poll;
}

uint32_t last_think_nodes()
{
    return g_nodes;
}

}

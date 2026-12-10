/*
 * bench.cpp
 *
 * Crumpy's Chess: engine speed benchmark, built with `make clean && make BENCH=1`.
 * Logs nodes and milliseconds for both engines through mGBA's debug log
 * (run with `mgba-qt -l 255 crumpys-chess.gba`).
 */
#ifdef CRUMPY_BENCH

#include "bn_core.h"
#include "bn_log.h"
#include "bn_string.h"
#include "bn_timer.h"
#include "bn_timers.h"

#include "ai_engine.h"
#include "chess_rules.h"
#include "mc_engine.h"
#include "mcu-max.h"

extern uint32_t mc_poll_count;

namespace
{
    rules::move_list bench_legal;

    bool bench_allowed(int from, int to)
    {
        return bench_legal.contains(from, to);
    }

    int elapsed_ms(bn::timer& timer)
    {
        return int(int64_t(timer.elapsed_ticks()) * 1000 / bn::timers::ticks_per_second());
    }

    // Plays a short opening on both engines to reach a middlegame position
    void play(const int* moves, int count)
    {
        for(int i = 0; i < count; i += 2)
        {
            mc::apply_move(moves[i], moves[i + 1]);
            ai::moved(moves[i], moves[i + 1]);
        }
    }
}

void run_benchmark()
{
    // e4 e5 Nf3 Nc6 Bc4 Nf6 d3 Bc5 (row 0 = rank 8)
    static constexpr int opening[] = { 52, 36, 12, 28, 62, 45, 1, 18, 61, 34, 6, 21, 51, 43, 5, 26 };

    for(int position = 0; position < 2; ++position)
    {
        mc::new_game(1234);
        ai::new_game();

        if(position == 1)
        {
            play(opening, 16);
        }

        for(uint32_t nodes : { 1000u, 4000u, 16000u })
        {
            ai::search_settings settings{ nodes, nodes * 3, 30, 0 };
            int from = -1, to = -1;
            bn::timer timer;
            rules::legal_moves(bench_legal);
            ai::think(settings, bench_allowed, from, to);
            int ms = elapsed_ms(timer);
            BN_LOG("mcumax pos ", position, " budget ", nodes, " nodes ", ai::last_think_nodes(),
                   " ms ", ms, " move ", from, "-", to);
        }

        // MicroChess at the current Normal settings
        mc::search_settings normal{ 2, 3, 3, 0, 0, 3000 };
        int from = -1, to = -1;
        mc_poll_count = 0;
        bn::timer timer;
        rules::legal_moves(bench_legal);
        mc::think(normal, bench_allowed, from, to);
        int ms = elapsed_ms(timer);
        BN_LOG("microchess pos ", position, " nodes ", mc::last_think_nodes(), " polls ", mc_poll_count,
               " ms ", ms, " move ", from, "-", to);
    }

    BN_LOG("bench done");

    while(true)
    {
        bn::core::update();
    }
}

#endif

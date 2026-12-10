// Desktop engine matches for Crumpy's Chess (not part of the GBA build).
//
//   make -f ai_match.mk && ./ai_match <games> <player A> <player B>
//
// Players:
//   mc:<level>                          MicroChess at main.cpp's level (0-2)
//   mx:<nodes>:<hard>:<depth>[:<blunder%>]  mcu-max
//
// Time is simulated at GBA speed, measured with the benchmark ROM
// (src/bench.cpp): MicroChess makes about 3.1 polls per GBA millisecond and
// mcu-max (ARM code in IWRAM) searches about 1,200 nodes per GBA second.
// Every game starts with 4 random plies; each pair of games swaps colours.
// After every move the harness checks that mcu-max's board and legal move
// count match MicroChess and the strict rules layer. RESYNC=1 also rebuilds
// mcu-max from a FEN of the board every 3 plies (the undo path).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <algorithm>

#include "MicroChess.h"
#include "mc_engine.h"
#include "chess_rules.h"
#include "ai_engine.h"
#include "mcu-max.h"

#undef printf

constexpr double mc_polls_per_ms = 3.1;
constexpr double mx_nodes_per_ms = 1.2;

static std::mt19937 rng;
static uint64_t polls = 0;
uint32_t mc_platform_millis() { return uint32_t(double(polls) / mc_polls_per_ms); }
void mc_platform_poll() { ++polls; }
void mc_platform_seed(uint32_t s) { rng.seed(s); }
uint32_t mc_platform_rand() { return rng(); }

static rules::move_list g_root;
static bool g_check(int from, int to) { return g_root.contains(from, to); }

static const mc::search_settings mc_levels[] = {
    { 1, 2, 2, 60, 10,  800 },
    { 2, 3, 3,  0,  0, 3000 },
    { 3, 4, 4,  0,  0, 7000 },
};

struct player
{
    std::string name;
    bool microchess = false;
    mc::search_settings mcs{};
    ai::search_settings mxs{};
    double total_ms = 0, max_ms = 0;
    int moves = 0;
};

static player parse(const char* spec)
{
    player p;
    p.name = spec;

    if(strncmp(spec, "mc:", 3) == 0)
    {
        p.microchess = true;
        p.mcs = mc_levels[atoi(spec + 3)];
    }
    else
    {
        unsigned nodes = 0, hard = 0, depth = 30, blunder = 0;
        sscanf(spec, "mx:%u:%u:%u:%u", &nodes, &hard, &depth, &blunder);
        p.mxs = { nodes, hard, uint8_t(depth), uint8_t(blunder) };
    }

    return p;
}

static int material(int side)
{
    static const int values[] = { 0, 1, 3, 3, 5, 9, 0 };
    int total = 0;
    for(int i = 0; i < 64; ++i)
    {
        mc::square_info s = mc::square(i);
        if(s.type != mc::EMPTY && s.side == side) total += values[s.type];
    }
    return total;
}

static int mismatches = 0;

static void check_sync(int ply)
{
    for(int i = 0; i < 64; ++i)
    {
        mc::square_info s = mc::square(i);
        mcumax_piece p = mcumax_get_piece(mcumax_square(((i >> 3) << 4) | (i & 7)));
        int type = MCUMAX_PIECE_TYPE(p);
        bool white = MCUMAX_PIECE_COLOR(p) == MCUMAX_WHITE;
        if(type != s.type || (type && white != (s.side == mc::WHITE)))
        {
            printf("board mismatch at ply %d square %d\n", ply, i);
            ++mismatches;
            return;
        }
    }

    int mx_side = mcumax_get_current_side() == MCUMAX_WHITE ? mc::WHITE : mc::BLACK;
    uint32_t count = mcumax_search_valid_moves(nullptr, 0);
    if(mx_side != mc::side_to_move() || int(count) != g_root.count)
    {
        printf("legal move mismatch at ply %d: mcu-max %u, rules %d\n", ply, count, g_root.count);
        ++mismatches;
    }
}

// Returns 1 if white wins, -1 if black wins, 0 for a draw
static int play_game(player& white, player& black, uint32_t seed, bool verbose)
{
    rng.seed(seed);
    mc::new_game(seed);
    ai::new_game();

    for(int ply = 0; ply < 240; ++ply)
    {
        rules::legal_moves(g_root);
        rules::outcome o = rules::evaluate_position(g_root);
        check_sync(ply);

        if(o == rules::outcome::checkmate) return mc::side_to_move() == mc::WHITE ? -1 : 1;
        if(o != rules::outcome::playing) return 0;

        int from = -1, to = -1;

        if(ply < 4)
        {
            const auto& m = g_root.moves[rng() % g_root.count];
            from = m.from;
            to = m.to;
        }
        else
        {
            player& p = mc::side_to_move() == mc::WHITE ? white : black;
            bool ok;
            double ms;

            if(p.microchess)
            {
                uint64_t before = polls;
                ok = mc::think(p.mcs, g_check, from, to);
                ms = double(polls - before) / mc_polls_per_ms;
            }
            else
            {
                ok = ai::think(p.mxs, g_check, from, to);
                ms = ai::last_think_nodes() / mx_nodes_per_ms;
            }

            p.total_ms += ms;
            p.max_ms = std::max(p.max_ms, ms);
            ++p.moves;

            if(!ok || !g_root.contains(from, to))
            {
                printf("%s: no legal move (ply %d), playing a random one\n", p.name.c_str(), ply);
                const auto& m = g_root.moves[rng() % g_root.count];
                from = m.from;
                to = m.to;
            }
        }

        if(verbose) printf("%c%d%c%d ", 'a' + (from & 7), 8 - (from >> 3), 'a' + (to & 7), 8 - (to >> 3));

        mc::move_result r = mc::apply_move(from, to);
        ai::moved(from, to);

        // RESYNC=1: rebuild mcu-max from the board via FEN every 3 plies (as
        // after an undo), to test the FEN path
        if(getenv("RESYNC") && ply % 3 == 0)
        {
            ai::resync();
        }

        if(r.repetition) return 0;
    }

    // Adjudicate long games on material
    int diff = material(mc::WHITE) - material(mc::BLACK);
    return diff >= 3 ? 1 : diff <= -3 ? -1 : 0;
}

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);

    if(argc < 4)
    {
        printf("usage: ai_match <games> <player A> <player B>\n");
        return 1;
    }

    int games = atoi(argv[1]);
    player a = parse(argv[2]);
    player b = parse(argv[3]);
    bool verbose = getenv("VERBOSE");
    int wins = 0, losses = 0, draws = 0;

    for(int g = 0; g < games; ++g)
    {
        bool a_white = g % 2 == 0;
        int result = a_white ? play_game(a, b, 1000 + g / 2, verbose) : play_game(b, a, 1000 + g / 2, verbose);
        int for_a = a_white ? result : -result;
        (for_a > 0 ? wins : for_a < 0 ? losses : draws)++;
        if(verbose) printf("\n");
        printf("game %d: %s %s\n", g + 1, a.name.c_str(), for_a > 0 ? "wins" : for_a < 0 ? "loses" : "draws");
    }

    printf("%s vs %s: +%d -%d =%d  (score %.0f%%)\n", a.name.c_str(), b.name.c_str(), wins, losses, draws,
           100.0 * (wins + draws * 0.5) / games);

    for(player* p : { &a, &b })
    {
        if(p->moves)
            printf("  %s: avg %.1fs, max %.1fs per move (GBA time)\n", p->name.c_str(),
                   p->total_ms / p->moves / 1000, p->max_ms / 1000);
    }

    printf("sync mismatches: %d\n", mismatches);
    return mismatches ? 1 : 0;
}

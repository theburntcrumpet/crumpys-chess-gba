// Desktop test harness for the Crumpy's Chess engine port and rules layer.
// Build: see tests/Makefile. Not part of the GBA build.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <random>

#include "MicroChess.h"
#include "mc_engine.h"
#include "chess_rules.h"

#undef printf   // MicroChess.h compiles console printing out of the engine

extern board_t board;
extern game_t game;

static std::mt19937 rng;
static auto t0 = std::chrono::steady_clock::now();
uint32_t mc_platform_millis()
{
    return uint32_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
}
static uint64_t polls = 0;
void mc_platform_poll() { ++polls; }
void mc_platform_seed(uint32_t s) { rng.seed(s); }
uint32_t mc_platform_rand() { return rng(); }

// --- FEN loader writing straight into the engine (test only) ---------------
static void load_fen(const char* fen)
{
    mc::new_game(1);
    board.clear();
    int r = 0, c = 0;
    const char* p = fen;
    for(; *p && *p != ' '; ++p)
    {
        if(*p == '/') { ++r; c = 0; continue; }
        if(*p >= '1' && *p <= '8') { c += *p - '0'; continue; }
        const char* types = "pnbrqk";
        const char* t = strchr(types, tolower(*p));
        Piece piece = makeSpot(Piece(t - types + 1), isupper(*p) ? White : Black, True, False);
        board.set(c + r * 8, piece);
        ++c;
    }
    ++p;
    game.init();
    game.turn = (*p == 'w') ? White : Black;
    p += 2;
    // castling rights: clear 'moved' on king/rook that may castle
    for(; *p && *p != ' '; ++p)
    {
        int row = isupper(*p) ? 7 : 0;
        int rook_col = (tolower(*p) == 'k') ? 7 : 0;
        board.set(4 + row * 8, setMoved(board.get(4 + row * 8), False));
        board.set(rook_col + row * 8, setMoved(board.get(rook_col + row * 8), False));
    }
    ++p;
    if(*p != '-')
    {
        int col = p[0] - 'a';
        int row = '8' - p[1];
        // fake the last move as the matching double pawn push
        int to_row = (row == 2) ? 3 : 4;
        int from_row = (row == 2) ? 1 : 6;
        game.last_move = move_t(col + from_row * 8, col + to_row * 8, 0);
    }
    for(int i = 0; i < 64; ++i)
    {
        Piece pc = board.get(i);
        if(getType(pc) == King) (getSide(pc) == White ? game.wking : game.bking) = i;
        // pawns on their start rank are 'unmoved'
        if(getType(pc) == Pawn && ((getSide(pc) == White && i / 8 == 6) || (getSide(pc) == Black && i / 8 == 1)))
            board.set(i, setMoved(pc, False));
    }
    game.set_pieces_from_board(board);
}

static uint64_t perft(int depth)
{
    rules::move_list list;
    rules::legal_moves(list);
    if(depth == 1) return uint64_t(list.count);
    uint64_t n = 0;
    mc::state_blob blob;
    mc::save_state(blob);
    for(int i = 0; i < list.count; ++i)
    {
        mc::apply_move(list.moves[i].from, list.moves[i].to);
        n += perft(depth - 1);
        mc::load_state(blob);
    }
    return n;
}

static bool g_check(int from, int to);
static rules::move_list g_root;
static bool g_check(int from, int to) { return g_root.contains(from, to); }

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    int failures = 0;

    // Perft (promotions count once: the engine only promotes to a queen, so
    // positions with promotions are checked against queen-only reference counts)
    struct { const char* name; const char* fen; int depth; uint64_t expected; } cases[] = {
        { "start", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 4, 197281 },
        { "kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 3, 97862 },
        { "pos3", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624 },
        { "ep pin", "8/8/8/K2pP2r/8/8/8/7k w - d6 0 1", 1, 6 },
    };
    if(!getenv("SKIP_PERFT")) for(auto& c : cases)
    {
        load_fen(c.fen);
        uint64_t n = perft(c.depth);
        bool ok = n == c.expected;
        failures += !ok;
        printf("perft %-9s d%d = %llu (expected %llu) %s\n", c.name, c.depth, (unsigned long long) n,
               (unsigned long long) c.expected, ok ? "OK" : "FAIL");
    }

    // AI vs AI soak test
    int games = argc > 1 ? atoi(argv[1]) : 20;
    int level = argc > 2 ? atoi(argv[2]) : 1;
    mc::search_settings levels[] = {
        { 1, 2, 2, 50, 10, 1000 },   // easy
        { 2, 3, 3, 0, 0, 3000 },     // normal
        { 3, 4, 4, 0, 0, 6000 },     // hard
    };
    mc::search_settings s = levels[level];
    s.time_limit_ms = s.time_limit_ms / 20;   // desktop is much faster than a GBA
    int results[5] = {};
    int fallbacks = 0, total_moves = 0;
    uint32_t longest = 0;
    for(int g = 0; g < games; ++g)
    {
        mc::new_game(1000 + g);
        rules::outcome o = rules::outcome::playing;
        int plies = 0;
        while(plies < 300)
        {
            rules::legal_moves(g_root);
            o = rules::evaluate_position(g_root);
            if(o != rules::outcome::playing) break;
            int from, to;
            uint32_t t = mc_platform_millis();
            bool ok = mc::think(s, g_check, from, to);
            uint32_t dt = mc_platform_millis() - t;
            longest = std::max(longest, dt);
            if(getenv("VERBOSE")) printf("ply %d think %u ms nodes %u\n", plies, dt, game.stats.move_stats.counter());
            if(!ok)
            {
                ++fallbacks;
                const auto& m = g_root.moves[rng() % g_root.count];
                from = m.from; to = m.to;
            }
            if(!g_root.contains(from, to)) { printf("ILLEGAL engine move!\n"); ++failures; break; }
            if(!game.compare_pieces_to_board(board)) { printf("mismatch after think (ply %d)\n", plies); }
            mc::apply_move(from, to);
            ++total_moves;
            ++plies;
            if(!game.compare_pieces_to_board(board)) { printf("piece list mismatch\n"); ++failures; }
        }
        results[int(o)]++;
    }
    printf("soak level %d: %d games, %d moves, fallbacks %d, longest think %u ms (desktop), polls %llu\n",
           level, games, total_moves, fallbacks, longest, (unsigned long long) polls);
    printf("  unfinished %d, checkmate %d, stalemate %d, insufficient %d\n",
           results[0], results[1], results[2], results[3]);
    printf("%s\n", failures ? "FAILURES" : "ALL OK");
    return failures ? 1 : 0;
}

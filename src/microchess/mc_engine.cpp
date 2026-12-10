/**
 * mc_engine.cpp
 *
 * Crumpy's Chess: front-end API around the MicroChess engine. Replaces the
 * original take_turn()/setup() driver loop from MicroChess.ino.
 */
#include "mc_engine.h"
#include "MicroChess.h"

extern board_t board;
extern game_t game;

namespace
{
    bool (*g_allowed)(int, int) = nullptr;
    uint32_t g_last_nodes = 0;

    Bool root_filter(index_t from, index_t to)
    {
        return g_allowed(from, to) ? True : False;
    }

    void apply_settings(const mc::search_settings& s)
    {
        game.options.white_human = False;
        game.options.black_human = False;
        game.options.profiling = False;
        game.options.minply = 1;
        game.options.maxply = s.max_ply;
        game.options.max_max_ply = s.max_max_ply;
        game.options.max_quiescent_ply = s.quiescent_ply;
        game.options.mistakes = s.mistakes;
        game.options.randskip = s.random_skip;
        game.options.integrate = False;
        game.options.alpha_beta_pruning = True;
        game.options.shuffle_pieces = True;
        game.options.openbook = False;
        game.options.live_update = False;
        game.options.continuous = False;
        game.options.random = True;
        game.options.time_limit = s.time_limit_ms;
    }
}

namespace mc
{

void new_game(uint32_t seed)
{
    game.options.seed = seed;
    randomSeed(seed);
    board.init();
    game.init();
}

square_info square(int index)
{
    Piece p = board.get(index);
    return square_info{ uint8_t(getType(p)), uint8_t(getSide(p)), bool(hasMoved(p)) };
}

int side_to_move() { return game.turn; }
int move_number() { return game.move_num; }
int last_from() { return game.last_move.from; }
int last_to() { return game.last_move.to; }
uint32_t last_think_nodes() { return g_last_nodes; }

bool think(const search_settings& settings, bool (*allowed)(int, int), int& from, int& to)
{
    // The search does not always restore the position perfectly (e.g. when it
    // times out part-way through), so snapshot everything and put it back after.
    static state_blob snapshot;
    save_state(snapshot);

    apply_settings(settings);

    // Same set-up as the AI branch of the original take_turn()
    move_t wmove = { -1, -1, MIN_VALUE };
    move_t bmove = { -1, -1, MAX_VALUE };

    game.stats.start_move_stats();
    game.stats.move_stats.depth = 0;

    reset_turn_flags();

    game.alpha = wmove.value;
    game.beta  = bmove.value;
    game.ply = 0;
    game.state = PLAYING;

    if (game.options.shuffle_pieces) {
        game.sort_pieces(game.turn);
        game.shuffle_pieces(SHUFFLE);
    }

    g_allowed = allowed;
    mc_root_filter = allowed ? root_filter : nullptr;

    choose_best_moves(wmove, bmove, consider_move);

    mc_root_filter = nullptr;
    game.stats.stop_move_stats();
    g_last_nodes = game.stats.move_stats.counter();

    // choose_best_moves() can flag stalemate/mate from its own heuristics; the
    // front-end decides game over with its own rules, so keep playing here.
    game.state = PLAYING;

    move_t const &best = game.turn ? wmove : bmove;
    from = best.from;
    to = best.to;

    load_state(snapshot);

    if (from < 0 || to < 0) {
        return false;
    }

    return !allowed || allowed(from, to);
}

move_result apply_move(int from, int to)
{
    move_result result;

    Piece const moving = board.get(from);
    Piece const target = board.get(to);

    result.capture = !isEmpty(target);
    result.en_passant = Pawn == getType(moving) && isEmpty(target) && (from % 8) != (to % 8);
    result.capture = result.capture || result.en_passant;
    result.castle = King == getType(moving) && abs((from % 8) - (to % 8)) == 2;
    result.promotion = Pawn == getType(moving) && (to / 8 == 0 || to / 8 == 7);

    reset_turn_flags();
    game.ply = 0;
    game.state = PLAYING;

    Bool const whites_turn = game.turn;
    index_t const piece_count = game.piece_count;

    // Same as the end of the original take_turn()
    move_t move = { index_t(from), index_t(to), 0 };
    move_t wmove = move;
    move_t bmove = move;
    piece_gen_t gen(move, wmove, bmove, consider_move, False);
    gen.move = move;
    gen.init(board, game);

    make_move(gen);

    check_kings();

    if (add_to_history(gen.move)) {
        result.repetition = true;
    }

    (void) whites_turn;
    game.turn = !game.turn;
    game.move_num++;

    // Delete any soft-deleted pieces for real
    if (piece_count != game.piece_count || result.capture) {
        for (index_t i = 0; i < game.piece_count; i++) {
            if (game.pieces[i].x == -1) {
                game.pieces[i] = game.pieces[--game.piece_count];
                break;
            }
        }
    }

    if (!game.compare_pieces_to_board(board)) {
        game.set_pieces_from_board(board);
    }

    game.state = PLAYING;
    return result;
}

void save_state(state_blob& blob)
{
    static_assert(sizeof(board_t) + sizeof(game_t) <= state_size, "state_blob too small");
    memcpy(blob.data, (const void*) &board, sizeof(board_t));
    memcpy(blob.data + sizeof(board_t), (const void*) &game, sizeof(game_t));
}

void load_state(const state_blob& blob)
{
    memcpy((void*) &board, blob.data, sizeof(board_t));
    memcpy((void*) &game, blob.data + sizeof(board_t), sizeof(game_t));
}

}

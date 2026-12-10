/**
 * mc_util.cpp
 *
 * the MicroChess project: https://github.com/ripred/MicroChess
 *
 * Crumpy's Chess port of chessutil.cpp: the parts of the original utility file
 * the engine needs (piece accessors, timeout, king-check scan, repetition
 * history), copied unchanged apart from the timeout() poll hook. Serial
 * console, LED and memory-probing code is replaced by the stubs at the end.
 */
#include "MicroChess.h"

extern game_t  game;

piece_gen_t::piece_gen_t(move_t &m) :
    move(m),
    wbest(m),
    bbest(m) {
    init(board, game);
}


piece_gen_t::piece_gen_t(move_t &m, move_t &wb, move_t &bb, generator_t *cb, Bool const eval) :
    move(m),
    wbest(wb),
    bbest(bb),
    callme(cb),
    evaluating(eval) {
    init(board, game);
}


void /*inline*/ piece_gen_t::init(board_t const &board, game_t const &game) {
    piece = board.get(move.from);
    type = getType(piece);
    side = getSide(piece);
    col = move.from % 8;
    row = move.from / 8;
    piece_index = game.find_piece(move.from);
    whites_turn = side;     // same as (White == side)
    cutoff = False;
    num_wmoves = 0;
    num_bmoves = 0;
}


// Utility functions

// get the Type of a Piece
Piece getType(Piece b)
{
    return Type & b;

} // getType(Piece b)


// see if a Piece is Empty
Bool isEmpty(Piece b)
{
    return getType(b) == Empty;

} // isEmpty(Piece b)


// get the value of a piece
int getValue(Piece b)
{
    return pieceValues[getType(b)]; 

} // getValue(Piece b)


// get the side for a Piece
Piece getSide(Piece b)
{ 
    return (Side & b) >> 3u; 

} // getSide(Piece b)


// see if a Piece has moved
Bool hasMoved(Piece b)
{ 
    return (Moved & b) == Moved; 

} // hasMoved(Piece b)


// see if a Piece is in check
Bool inCheck(Piece b)
{ 
    return (Check & b) == Check; 

} // inCheck(Piece b)


// set the Type of a Piece
Piece setType(Piece b, Piece type)
{ 
    return (b & ~Type) | (type & Type); 

} // setType(Piece b, Piece type)


// set the Color of a Piece
Piece setSide(Piece b, Piece side)
{
    return (b & ~Side) | ((side << 3u) & Side); 

} // setSide(Piece b, Piece side)


// set or reset the flag indicating a Piece as moved
Piece setMoved(Piece b, Bool hasMoved)
{ 
    return (b & ~Moved) | (hasMoved ? Moved : 0); 

} // setMoved(Piece b, Bool hasMoved)


// set or reset the flag indicating a Piece is in check
Piece setCheck(Piece b, Bool inCheck)
{ 
    return (b & ~Check) | (inCheck ? Check : 0); 

} // setCheck(Piece b, Bool inCheck)


// construct a Piece value
Piece makeSpot(Piece type, Piece side, unsigned char moved, unsigned char inCheck) {
    return setType(0, type) | setSide(0, side) | setMoved(0, moved) | setCheck(0, inCheck);

} // makeSpot(Piece type, Piece side, unsigned char moved, unsigned char inCheck)


// Check for a timeout during a turn
Bool timeout() {
    // Crumpy's Chess: give the front-end a chance to keep the display alive
    mc_platform_poll();

    if (0 == game.options.time_limit) {
        game.timeout1 = False;
        game.timeout2 = False;
        return False;
    }

    // We have TWO timeout flags; timeout1 and timeout2
    // 2 is set as soon as the timeout happens regardless of ply level
    // 1 is set when then timeout happens only for ply levels > 1 so that
    // we always evaluate all moves for ply level 0 and 1 and only timeout
    // for ply levels >= 2. This is necessary in order to allow the other 
    // side to determine if the king is in check after the initial move.

    // Set the true timeout flag regardless of ply level
    game.timeout2 = game.stats.move_stats.duration() >= game.options.time_limit;

    // Set the other timeout flag ONLY if we are above ply level 1*
    // NOTE: in order to truly set the game.white_king_in_check or the
    // game.black_king_in_check flags correctly WE CANNOT RELY ON THE FACT
    // THAT BOTH SIDES ARE EVALUATED DURING PLY 0. This only evaluates if
    // the king is in check from the outermost level and stops the responses
    // to any moves from being evaluated and this is necessary to stop moves
    // from being made that place a king in check. So we must allow both ply
    // level 0 and 1 to complete before we allow a timeout to stop the
    // evaluations:
    game.timeout1 = game.timeout2 && (game.ply > game.options.minply);

    if (game.timeout2) {
        show_timeout();
    }

    return game.timeout1;

} // timeout()


// Static function used to implement the visitor-pattern
// when checking for either king's check state
static void visitor(piece_gen_t &gen) {
    Piece const piece = board.get(gen.move.to);
    if (King == getType(piece)) {
        // This is a King; See which side it belongs to
        if (White == getSide(piece)) {
            game.white_king_in_check = True;
        }
        else {
            game.black_king_in_check = True;
        }
    }
}


// Enumerate over all available moves and set the game.white_king_in_check
// and game.black_king_in_check flags accordingly
void check_kings() {
    // Bool const wcheck = inCheck(board.get(game.wking));
    // Bool const bcheck = inCheck(board.get(game.bking));

    game.white_king_in_check = False;
    game.black_king_in_check = False;

    // Walk through the game.pieces[] list and set the king-in-check flags if necessary
    for (index_t i = 0; i < game.piece_count; i++) {
        if (-1 == game.pieces[i].x) { continue; }

        // Construct a move_t object with the starting location
        move_t move = { index_t(game.pieces[i].x + game.pieces[i].y * 8), -1, 0 };
        piece_gen_t gen(move, move, move, visitor, False);
        gen.move.value = gen.whites_turn ? MIN_VALUE : MAX_VALUE;

        if (Empty == gen.type) { continue; }

        // Evaluate the moves for this Piece Type and get the highest value move
        switch (gen.type) {
            case   Pawn:    add_pawn_moves(gen);    break;
            case Knight:    add_knight_moves(gen);  break;
            case Bishop:    add_bishop_moves(gen);  break;
            case   Rook:    add_rook_moves(gen);    break;
            case  Queen:    add_queen_moves(gen);   break;
            case   King:    add_king_moves(gen);    break;
            default: printf(Always, "bad type: line %d\n", __LINE__);   break;
        }

        // If both king's are in check then there's nothing else for us to do
        if (game.white_king_in_check && game.black_king_in_check) {
            // if (wcheck != game.white_king_in_check || bcheck != game.black_king_in_check) {
            //     printf(Debug1, "check mismatch at line %d\n", __LINE__);
            //     while (1) {}
            // }
            return;
        }

    } // for each piece on both sides

    // if (wcheck != game.white_king_in_check || bcheck != game.black_king_in_check) {
    //     printf(Debug1, "check mismatch at line %d\n", __LINE__);
    //     while (1) {}
    // }

} // check_kings()


////////////////////////////////////////////////////////////////////////////////////////
// see if a move would violate the move repetition rule
// 
// returns True if the move would violate the rule and end the game, otherwise False
Bool would_repeat(move_t const &move)
{
    // Stack Management
    // DECLARE ALL LOCAL VARIABLES USED IN THIS CONTEXT HERE AND
    // DO NOT MODIFY ANYTHING BEFORE CHECKING THE AVAILABLE STACK
    game_t::history_t m;
    index_t total, i;
    Bool result;

    //  Check for low stack space
    if (check_mem(ADD_MOVES)) { return False; }

    // Now we can alter local variables! 😎 

    total = MAX_REPS * 2 - 1;

    if (game.hist_count < total) {
        return False;
    }

    result = True;

    m = { move.from, move.to };

    for (i = 1; i < total; i += 2) {
        if (game.history[i].to == m.from && game.history[i].from == m.to) {
            m = game.history[i];
        }
        else {
            result = False;
            break;
        }
    }

    return result;

}   // would_repeat(move_t const &move)


////////////////////////////////////////////////////////////////////////////////////////
// Add a move to the partial history list and check for 3-move repetition
// 
// returns True if the move violates the rule and end the game, otherwise False
Bool add_to_history(move_t const &move)
{
    // Stack Management
    // DECLARE ALL LOCAL VARIABLES USED IN THIS CONTEXT HERE AND
    // DO NOT MODIFY ANYTHING BEFORE CHECKING THE AVAILABLE STACK
    Bool result;

    //  Check for low stack space
    if (check_mem(ADD_MOVES)) { return False; }

    // Now we can alter local variables! 😎 

    result = would_repeat(move);

    memmove(&game.history[1], &game.history[0], sizeof(game_t::history_t) * (ARRAYSZ(game.history) - 1));
    game.history[0] = { move.from, move.to };
    if (game.hist_count < index_t(ARRAYSZ(game.history))) {
        game.hist_count++;
    }

    return result;

}   // add_to_history(move_t const &move)


////////////////////////////////////////////////////////////////////////////////////////
// Stubs for the Arduino-only features (serial console, LEDs, stack probing)

// The GBA has plenty of stack for the configured ply depths, so never bail out
Bool check_mem(index_t const) { return False; }
int  freeMemory() { return 0x7FFF; }

void direct_write(index_t const, Bool const) { }
void set_led_strip(index_t const) { }
void init_led_strip() { }

// Moves are supplied directly by the front-end instead of over serial
Bool check_serial() { return False; }

// The original opening book is a scholar's-mate line; not used here
Bool check_book() { return False; }

void show() { }
void show_low_memory() { }
void show_quiescent_search() { }
void show_timeout() { }
void show_check() { }
void show_check_status() { }

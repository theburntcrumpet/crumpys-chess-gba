/**
 * board.cpp
 * 
 * the MicroChess project: https://github.com/ripred/MicroChess
 * 
 * implementation file for the board class
 * 
 */
#include <stdint.h>
#include "MicroChess.h"
#include "board.h"

board_t::board_t() {
    init();

} // board_t::board_t()


void board_t::clear() {
    for (index_t i = 0; i < index_t(BOARD_SIZE); i++) {
        set(i, Empty);
    }

} // board_t::clear()


void board_t::init() {
    clear();

    uint8_t pieces[8] = { Rook, Knight, Bishop, Queen, King, Bishop, Knight, Rook };
    for (index_t piece = 0; piece < 8; piece++) {
        set(piece, pieces[piece]);
        set(8 + piece, Pawn);
        set(48 + piece, Pawn);
        set(48 + piece, setSide(get(48 + piece), White));
        set(56 + piece, pieces[piece]);
        set(56 + piece, setSide(get(56 + piece), White));
    }

} // board_t::init()




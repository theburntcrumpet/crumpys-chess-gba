/**
 * board.h
 *
 * the MicroChess project: https://github.com/ripred/MicroChess
 *
 * The board_t class used to represent the state of the game board.
 *
 * Crumpy's Chess port: the original packed each square into 6-bit bit-fields
 * to save AVR RAM and type-punned them back into a Piece. On the GBA a plain
 * byte per square is smaller in code, faster, and has no uninitialised bits.
 * The Piece bit layout (type:3, side:1, moved:1, check:1) is unchanged.
 */
#ifndef BOARD_INCL
#define BOARD_INCL

#include <stdint.h>

class board_t {
    private:
    uint8_t squares[64];

    public:
    board_t();

    void init();

    void clear();

    Piece get(unsigned char index) const { return squares[index & 63]; }

    void set(unsigned char index, Piece const piece) { squares[index & 63] = piece & 0x3F; }

};  // board_t

#endif // BOARD_INCL

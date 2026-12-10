/**
 * chess_rules.cpp
 *
 * Crumpy's Chess: strict legal-move generation on top of the MicroChess board.
 */
#include "chess_rules.h"

#include "mc_engine.h"

namespace rules
{

namespace
{
    // Local copy of the position: bit 0-2 type, bit 3 side, bit 4 moved
    struct position
    {
        uint8_t sq[64];
        int side;
        int ep_target;      // square a pawn may capture onto en passant, or -1
    };

    constexpr uint8_t type_of(uint8_t p) { return p & 7; }
    constexpr int side_of(uint8_t p) { return (p >> 3) & 1; }
    constexpr bool moved(uint8_t p) { return (p & 0x10) != 0; }

    inline int col_of(int s) { return s & 7; }
    inline int row_of(int s) { return s >> 3; }
    inline bool on_board(int c, int r) { return c >= 0 && c < 8 && r >= 0 && r < 8; }

    // Direction White pawns travel in engine rows
    inline int forward(int side) { return side == mc::WHITE ? -1 : +1; }

    void load(position& pos)
    {
        for(int i = 0; i < 64; ++i)
        {
            mc::square_info info = mc::square(i);
            pos.sq[i] = info.type ? uint8_t(info.type | (info.side << 3) | (info.moved ? 0x10 : 0)) : 0;
        }

        pos.side = mc::side_to_move();
        pos.ep_target = -1;

        int from = mc::last_from();
        int to = mc::last_to();

        if(from >= 0 && to >= 0)
        {
            uint8_t p = pos.sq[to];

            if(type_of(p) == mc::PAWN && col_of(from) == col_of(to) &&
                    (row_of(from) - row_of(to) == 2 || row_of(to) - row_of(from) == 2))
            {
                pos.ep_target = col_of(to) + ((row_of(from) + row_of(to)) / 2) * 8;
            }
        }
    }

    bool attacked(const position& pos, int s, int by)
    {
        int c = col_of(s);
        int r = row_of(s);

        // Pawns: a pawn of side 'by' attacks diagonally forward
        int pr = r - forward(by);

        for(int dc = -1; dc <= 1; dc += 2)
        {
            if(on_board(c + dc, pr))
            {
                uint8_t p = pos.sq[c + dc + pr * 8];

                if(type_of(p) == mc::PAWN && side_of(p) == by)
                {
                    return true;
                }
            }
        }

        static constexpr int8_t knight[8][2] = { {1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1} };

        for(const auto& d : knight)
        {
            if(on_board(c + d[0], r + d[1]))
            {
                uint8_t p = pos.sq[c + d[0] + (r + d[1]) * 8];

                if(type_of(p) == mc::KNIGHT && side_of(p) == by)
                {
                    return true;
                }
            }
        }

        static constexpr int8_t dirs[8][2] = { {1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1} };

        for(int d = 0; d < 8; ++d)
        {
            bool straight = d < 4;
            int x = c + dirs[d][0];
            int y = r + dirs[d][1];
            int dist = 1;

            while(on_board(x, y))
            {
                uint8_t p = pos.sq[x + y * 8];

                if(p)
                {
                    if(side_of(p) == by)
                    {
                        int t = type_of(p);

                        if(t == mc::QUEEN || (t == mc::KING && dist == 1) ||
                                (straight && t == mc::ROOK) || (!straight && t == mc::BISHOP))
                        {
                            return true;
                        }
                    }

                    break;
                }

                x += dirs[d][0];
                y += dirs[d][1];
                ++dist;
            }
        }

        return false;
    }

    int find_king(const position& pos, int side)
    {
        for(int i = 0; i < 64; ++i)
        {
            if(type_of(pos.sq[i]) == mc::KING && side_of(pos.sq[i]) == side)
            {
                return i;
            }
        }

        return -1;
    }

    // Does playing from->to leave the mover's king safe?
    bool king_safe_after(const position& pos, int from, int to)
    {
        position next = pos;
        uint8_t p = next.sq[from];

        if(type_of(p) == mc::PAWN && to == pos.ep_target)
        {
            next.sq[col_of(to) + row_of(from) * 8] = 0;
        }

        next.sq[to] = p;
        next.sq[from] = 0;

        int king = find_king(next, pos.side);
        return king < 0 || !attacked(next, king, 1 - pos.side);
    }

    void add(const position& pos, move_list& list, int from, int to)
    {
        if(list.count < max_moves && king_safe_after(pos, from, to))
        {
            list.moves[list.count++] = move{ int8_t(from), int8_t(to) };
        }
    }

    void generate(const position& pos, move_list& list)
    {
        list.count = 0;
        int side = pos.side;
        int enemy = 1 - side;

        for(int s = 0; s < 64; ++s)
        {
            uint8_t p = pos.sq[s];

            if(! p || side_of(p) != side)
            {
                continue;
            }

            int c = col_of(s);
            int r = row_of(s);

            switch(type_of(p))
            {

            case mc::PAWN:
            {
                int f = forward(side);
                int start_row = side == mc::WHITE ? 6 : 1;

                if(on_board(c, r + f) && ! pos.sq[c + (r + f) * 8])
                {
                    add(pos, list, s, c + (r + f) * 8);

                    if(r == start_row && ! pos.sq[c + (r + 2 * f) * 8])
                    {
                        add(pos, list, s, c + (r + 2 * f) * 8);
                    }
                }

                for(int dc = -1; dc <= 1; dc += 2)
                {
                    if(on_board(c + dc, r + f))
                    {
                        int t = c + dc + (r + f) * 8;
                        uint8_t q = pos.sq[t];

                        if((q && side_of(q) == enemy) || t == pos.ep_target)
                        {
                            add(pos, list, s, t);
                        }
                    }
                }
                break;
            }

            case mc::KNIGHT:
            {
                static constexpr int8_t knight[8][2] = { {1,2},{2,1},{-1,2},{-2,1},{1,-2},{2,-1},{-1,-2},{-2,-1} };

                for(const auto& d : knight)
                {
                    if(on_board(c + d[0], r + d[1]))
                    {
                        int t = c + d[0] + (r + d[1]) * 8;

                        if(! pos.sq[t] || side_of(pos.sq[t]) == enemy)
                        {
                            add(pos, list, s, t);
                        }
                    }
                }
                break;
            }

            default:
            {
                static constexpr int8_t dirs[8][2] = { {1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1} };
                int type = type_of(p);
                int first = type == mc::BISHOP ? 4 : 0;
                int last = type == mc::ROOK ? 4 : 8;
                bool slider = type != mc::KING;

                for(int d = first; d < last; ++d)
                {
                    int x = c + dirs[d][0];
                    int y = r + dirs[d][1];

                    while(on_board(x, y))
                    {
                        int t = x + y * 8;

                        if(pos.sq[t])
                        {
                            if(side_of(pos.sq[t]) == enemy)
                            {
                                add(pos, list, s, t);
                            }

                            break;
                        }

                        add(pos, list, s, t);

                        if(! slider)
                        {
                            break;
                        }

                        x += dirs[d][0];
                        y += dirs[d][1];
                    }
                }

                // Castling: king and rook unmoved, squares between empty, and
                // the king not in, through or into check.
                if(type == mc::KING && ! moved(p) && c == 4 && r == (side == mc::WHITE ? 7 : 0) &&
                        ! attacked(pos, s, enemy))
                {
                    int base = r * 8;
                    uint8_t rook_h = pos.sq[base + 7];
                    uint8_t rook_a = pos.sq[base + 0];

                    if(type_of(rook_h) == mc::ROOK && side_of(rook_h) == side && ! moved(rook_h) &&
                            ! pos.sq[base + 5] && ! pos.sq[base + 6] &&
                            ! attacked(pos, base + 5, enemy))
                    {
                        add(pos, list, s, base + 6);
                    }

                    if(type_of(rook_a) == mc::ROOK && side_of(rook_a) == side && ! moved(rook_a) &&
                            ! pos.sq[base + 1] && ! pos.sq[base + 2] && ! pos.sq[base + 3] &&
                            ! attacked(pos, base + 3, enemy))
                    {
                        add(pos, list, s, base + 2);
                    }
                }
                break;
            }
            }
        }
    }
}

bool move_list::contains(int from, int to) const
{
    for(int i = 0; i < count; ++i)
    {
        if(moves[i].from == from && moves[i].to == to)
        {
            return true;
        }
    }

    return false;
}

void legal_moves(move_list& list)
{
    position pos;
    load(pos);
    generate(pos, list);
}

bool in_check()
{
    position pos;
    load(pos);

    int king = find_king(pos, pos.side);
    return king >= 0 && attacked(pos, king, 1 - pos.side);
}

int king_square(int side)
{
    position pos;
    load(pos);
    return find_king(pos, side);
}

outcome evaluate_position(const move_list& legal)
{
    if(legal.count == 0)
    {
        return in_check() ? outcome::checkmate : outcome::stalemate;
    }

    // Insufficient material: K v K, K+minor v K, K+B v K+B (same colour bishops)
    int minors[2] = { 0, 0 };
    int bishop_colour[2] = { -1, -1 };

    for(int i = 0; i < 64; ++i)
    {
        mc::square_info info = mc::square(i);

        switch(info.type)
        {

        case mc::EMPTY:
        case mc::KING:
            break;

        case mc::KNIGHT:
            minors[info.side] += 1;
            bishop_colour[info.side] = 2;   // not a lone bishop
            break;

        case mc::BISHOP:
            minors[info.side] += 1;
            bishop_colour[info.side] = bishop_colour[info.side] < 0 ? ((i & 7) + (i >> 3)) & 1 : 2;
            break;

        default:
            return outcome::playing;
        }
    }

    if(minors[0] + minors[1] <= 1)
    {
        return outcome::insufficient_material;
    }

    if(minors[0] == 1 && minors[1] == 1 && bishop_colour[0] < 2 && bishop_colour[0] == bishop_colour[1])
    {
        return outcome::insufficient_material;
    }

    return outcome::playing;
}

}

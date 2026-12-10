/*
 * Crumpy's Chess
 *
 * A chess game for the Game Boy Advance built with Butano, using a port of the
 * MicroChess engine (https://github.com/ripred/MicroChess, MIT) for the AI.
 *
 * Controls
 *   D-pad    move the cursor
 *   A        pick up a piece / drop it on a highlighted square
 *   B        put the piece back
 *   L        undo your last move
 *   START    menu (resume, undo, new game)
 */
#include "bn_algorithm.h"
#include "bn_camera_ptr.h"
#include "bn_core.h"
#include "bn_keypad.h"
#include "bn_math.h"
#include "bn_sound_item.h"
#include "bn_sound_items.h"
#include "bn_regular_bg_ptr.h"
#include "bn_sprite_ptr.h"
#include "bn_sprite_text_generator.h"
#include "bn_string.h"
#include "bn_timer.h"
#include "bn_timers.h"
#include "bn_vector.h"
#include "bn_optional.h"

#include "bn_regular_bg_items_chess_board.h"
#include "bn_sprite_items_labels.h"
#include "bn_sprite_items_marks.h"
#include "bn_sprite_items_pieces.h"

#include "crumpy_font.h"
#include "chess_rules.h"
#include "mc_engine.h"
#include "ai_engine.h"

namespace
{

// ---------------------------------------------------------------------------
// Layout (screen is 240x160, Butano coordinates are relative to its centre)
// ---------------------------------------------------------------------------
constexpr int square_size = 20;
constexpr int board_left = 12;                 // rank-label gutter to the left
constexpr int sidebar_centre_x = 87;           // centre of the 67px sidebar
constexpr int sidebar_left_x = 56;

// Sprite graphics indices
constexpr int mark_cursor = 0;                 // and 1: pulse frame
constexpr int mark_selected = 2;
constexpr int mark_dot = 3;
constexpr int mark_capture = 4;
constexpr int mark_last = 5;
constexpr int mark_check = 6;

constexpr int label_rank_1 = 0;                // labels: ranks 1-8, then files A-H
constexpr int label_file_a = 8;

// Draw order: lower z is on top
constexpr int z_cursor = 0;
constexpr int z_hint = 5;
constexpr int z_moving = 8;
constexpr int z_piece = 10;
constexpr int z_check = 12;
constexpr int z_selected = 15;
constexpr int z_last = 20;

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------
enum class mode_type { play_white, play_black, two_player };
constexpr int level_count = 6;

struct level_info
{
    const char* name;
    ai::search_settings search;
};

// CPU levels (mcu-max). node_max sets the strength; node_hard_max caps the
// time (mcu-max searches about 1,200 nodes a second on the GBA). The two
// lowest levels search one ply and sometimes play a random move. Tuned with
// tests/ai_match: each level beats the one before it 59-79% of the time, and
// even Novice beats the old MicroChess Normal level.
constexpr level_info levels[level_count] = {
    { "Novice", {   20,   100,  1, 50 } },    // instant
    { "Easy",   {   30,   200,  1, 25 } },    // instant
    { "Casual", {  100,   400,  2, 10 } },    // about 0.2s
    { "Normal", {  600,  2400, 30,  0 } },    // about 1s, at most 2s
    { "Hard",   { 2500,  7000, 30,  0 } },    // about 4s, at most 6s
    { "Expert", { 5000, 12000, 30,  0 } },    // about 7s, at most 10s
};

struct settings_type
{
    mode_type mode = mode_type::play_white;
    int level = 3;
};

settings_type settings;

bool flipped()
{
    return settings.mode == mode_type::play_black;
}

bool is_human(int side)
{
    switch(settings.mode)
    {

    case mode_type::play_white:
        return side == mc::WHITE;

    case mode_type::play_black:
        return side == mc::BLACK;

    default:
        return true;
    }
}

// ---------------------------------------------------------------------------
// Board coordinates
// ---------------------------------------------------------------------------
int display_col(int index)
{
    int col = index & 7;
    return flipped() ? 7 - col : col;
}

int display_row(int index)
{
    int row = index >> 3;
    return flipped() ? 7 - row : row;
}

int index_from_display(int dcol, int drow)
{
    return flipped() ? (7 - dcol) + (7 - drow) * 8 : dcol + drow * 8;
}

bn::fixed_point display_position(int dcol, int drow)
{
    return bn::fixed_point(board_left + dcol * square_size + square_size / 2 - 120,
                           drow * square_size + square_size / 2 - 80);
}

bn::fixed_point square_position(int index)
{
    return display_position(display_col(index), display_row(index));
}

int piece_graphics(const mc::square_info& info)
{
    return (info.side == mc::WHITE ? 0 : 6) + info.type - 1;
}

// ---------------------------------------------------------------------------
// Board camera: the board background and every board sprite follow it, so
// moving it shakes the whole board (the sidebar text stays put).
// ---------------------------------------------------------------------------
bn::optional<bn::camera_ptr> board_camera;

bn::sprite_ptr board_sprite(const bn::sprite_item& item, const bn::fixed_point& position, int graphics, int z)
{
    bn::sprite_ptr sprite = item.create_sprite(position, graphics);
    sprite.set_z_order(z);
    sprite.set_camera(*board_camera);
    return sprite;
}

// 0..1 bump over t in [0, 1] (half a sine wave)
bn::fixed bump(bn::fixed t)
{
    return bn::degrees_lut_sin_safe(t * 180);
}

// ---------------------------------------------------------------------------
// Sound effects (all generated by tools/make_sounds.py)
// ---------------------------------------------------------------------------
uint32_t sfx_rng = 0x9e3779b9;
int sound_frames = 0;           // frames until the last effect has finished

// Plays an effect. 'column' pans it towards that side of the board (-1 for
// centre) and the pitch wobbles slightly so repeated moves don't sound
// mechanical.
void play_sfx(const bn::sound_item& item, int length_ms, int column = -1, bn::fixed volume = 1,
              bn::fixed speed = 1)
{
    sfx_rng = sfx_rng * 1664525u + 1013904223u;
    bn::fixed wobble = bn::fixed(int((sfx_rng >> 24) % 13) - 6) / 100;
    bn::fixed panning = column < 0 ? bn::fixed(0) : (bn::fixed(column) - bn::fixed(3.5)) / 10;
    item.play(volume, speed + wobble, panning);
    sound_frames = bn::max(sound_frames, length_ms * 60 / 1000 + 2);
}

// ---------------------------------------------------------------------------
// Engine platform hooks
// ---------------------------------------------------------------------------
bn::optional<bn::timer> engine_timer;
uint32_t rng_state = 0x1234567;

// Legal moves for the side to move, shared with the engine's root filter
rules::move_list legal;

bool allowed_root_move(int from, int to)
{
    return legal.contains(from, to);
}

// ---------------------------------------------------------------------------
// Sidebar text
// ---------------------------------------------------------------------------
class sidebar_type
{

public:
    explicit sidebar_type(bn::sprite_text_generator& text) :
        _text(text)
    {
    }

    void clear()
    {
        for(auto& line : _lines)
        {
            line.clear();
        }
    }

    void set(int line, const bn::string_view& value, bool centred = true)
    {
        auto& sprites = _lines[line];
        sprites.clear();

        if(! value.empty())
        {
            int y = -55 + line * 11;

            if(centred)
            {
                _text.set_center_alignment();
                _text.generate(sidebar_centre_x, y, value, sprites);
            }
            else
            {
                _text.set_left_alignment();
                _text.generate(sidebar_left_x, y, value, sprites);
            }
        }
    }

    static constexpr int line_count = 12;

private:
    bn::sprite_text_generator& _text;
    bn::vector<bn::sprite_ptr, 6> _lines[line_count];
};

// ---------------------------------------------------------------------------
// Board view: pieces, hints, cursor, and their animations
// ---------------------------------------------------------------------------
class board_view
{

public:
    board_view()
    {
        for(int r = 0; r < 8; ++r)
        {
            bn::sprite_ptr label = board_sprite(bn::sprite_items::labels,
                                                bn::fixed_point(board_left / 2 - 120, r * square_size + square_size / 2 - 80),
                                                0, z_piece);
            _rank_labels.push_back(bn::move(label));
        }

        refresh_labels();
    }

    void refresh_labels()
    {
        for(int r = 0; r < 8; ++r)
        {
            // display row 0 is rank 8 (or rank 1 when flipped)
            int rank = flipped() ? r + 1 : 8 - r;
            _rank_labels[r].set_tiles(bn::sprite_items::labels.tiles_item(), label_rank_1 + rank - 1);
        }
    }

    void rebuild_pieces()
    {
        _pieces.clear();
        _lifted = -1;

        for(int i = 0; i < 64; ++i)
        {
            _piece_at[i] = -1;
            mc::square_info info = mc::square(i);

            if(info.type != mc::EMPTY)
            {
                _piece_at[i] = _pieces.size();
                _pieces.push_back(board_sprite(bn::sprite_items::pieces, square_position(i), piece_graphics(info), z_piece));
            }
        }

        refresh_last_move();
        refresh_check();
    }

    bn::sprite_ptr* piece_sprite(int index)
    {
        return index >= 0 && _piece_at[index] >= 0 ? &_pieces[_piece_at[index]] : nullptr;
    }

    void refresh_last_move()
    {
        _last.clear();
        int from = mc::last_from();
        int to = mc::last_to();

        if(from >= 0 && to >= 0)
        {
            for(int s : { from, to })
            {
                _last.push_back(board_sprite(bn::sprite_items::marks, square_position(s), mark_last, z_last));
            }
        }
    }

    void refresh_check()
    {
        _check.reset();

        if(rules::in_check())
        {
            int king = rules::king_square(mc::side_to_move());

            if(king >= 0)
            {
                _check = board_sprite(bn::sprite_items::marks, square_position(king), mark_check, z_check);
            }
        }
    }

    // Moves the piece on 'from' to 'to' (before the engine board is updated):
    // a hop with an arc, the castling rook sliding across, the captured piece
    // spinning away and a squash on landing. 'land' runs on the landing
    // frame and 'tick' runs one frame.
    template<typename Land, typename Tick>
    void animate_move(int from, int to, Land&& land, Tick&& tick)
    {
        bn::sprite_ptr* mover = piece_sprite(from);

        if(! mover)
        {
            return;
        }

        mc::square_info info = mc::square(from);
        int dcols = bn::abs(display_col(to) - display_col(from));
        int drows = bn::abs(display_row(to) - display_row(from));
        int distance = bn::max(dcols, drows);

        // castling: the rook moves too
        bn::sprite_ptr* rook = nullptr;
        bn::fixed_point rook_start, rook_end;

        if(info.type == mc::KING && dcols == 2)
        {
            int row = from & ~7;
            bool king_side = (to & 7) > (from & 7);
            int rook_from = row + (king_side ? 7 : 0);
            rook = piece_sprite(rook_from);
            rook_start = square_position(rook_from);
            rook_end = square_position(row + (king_side ? 5 : 3));
        }

        // captured piece (en passant takes the pawn beside the target)
        int captured_square = -1;

        if(mc::square(to).type != mc::EMPTY)
        {
            captured_square = to;
        }
        else if(info.type == mc::PAWN && (from & 7) != (to & 7))
        {
            captured_square = (from & ~7) | (to & 7);
        }

        bn::sprite_ptr* captured = piece_sprite(captured_square);

        bn::fixed_point start = square_position(from);
        bn::fixed_point end = square_position(to);
        int frames = bn::min(8 + distance * 2, 20);
        bn::fixed height = info.type == mc::KNIGHT ? 10 : 2 + distance;
        mover->set_z_order(z_moving);

        for(int f = 1; f <= frames; ++f)
        {
            bn::fixed linear = bn::fixed(f) / frames;
            bn::fixed t = linear * (2 - linear);   // ease out
            bn::fixed_point arc(0, height * bump(linear));
            mover->set_position(start + (end - start) * t - arc);

            if(rook)
            {
                rook->set_position(rook_start + (rook_end - rook_start) * t - arc / 2);
            }

            tick();
        }

        land();

        // landing: squash and settle, while a captured piece spins away
        static constexpr bn::fixed squash_x[] = { 1.25, 1.12, 0.94, 1.02, 1 };
        static constexpr bn::fixed squash_y[] = { 0.78, 0.9, 1.06, 0.99, 1 };
        constexpr int impact_frames = 12;

        for(int f = 0; f < impact_frames; ++f)
        {
            if(f < 5)
            {
                mover->set_scale(squash_x[f], squash_y[f]);
                // keep the base of the piece on the square
                mover->set_position(end + bn::fixed_point(0, (1 - squash_y[f]) * 9));
            }

            if(captured)
            {
                if(f == impact_frames - 1)
                {
                    captured->set_visible(false);
                }
                else
                {
                    bn::fixed t = bn::fixed(f + 1) / impact_frames;
                    captured->set_scale(bn::max(1 - t, bn::fixed(0.1)));
                    captured->set_rotation_angle_safe(t * 300);
                    captured->set_position(square_position(captured_square) + bn::fixed_point(t * 6, -t * 10));
                }
            }

            tick();
        }
    }

    // A freshly promoted queen pops in
    template<typename Tick>
    void animate_promotion(int square, Tick&& tick)
    {
        if(bn::sprite_ptr* queen = piece_sprite(square))
        {
            static constexpr bn::fixed scales[] = { 1.5, 1.4, 1.25, 1.1, 0.95, 0.92, 1, 1.03, 1 };

            for(bn::fixed scale : scales)
            {
                queen->set_scale(scale);
                tick();
            }
        }
    }

    // New game: pieces drop onto the board rank by rank and bounce
    template<typename Tick>
    void animate_drop_in(Tick&& tick)
    {
        constexpr int fall_frames = 14;
        constexpr int bounce_frames = 6;
        int total = 0;

        for(int i = 0; i < 64; ++i)
        {
            if(piece_sprite(i))
            {
                total = bn::max(total, drop_delay(i) + fall_frames + bounce_frames);
            }
        }

        for(int f = 0; f <= total; ++f)
        {
            for(int i = 0; i < 64; ++i)
            {
                if(bn::sprite_ptr* sprite = piece_sprite(i))
                {
                    int local = f - drop_delay(i);
                    bn::fixed offset;

                    if(local < 0)
                    {
                        offset = -200;
                    }
                    else if(local < fall_frames)
                    {
                        bn::fixed t = bn::fixed(fall_frames - local) / fall_frames;
                        offset = -200 * t * t;    // accelerate as it falls
                    }
                    else if(local < fall_frames + bounce_frames)
                    {
                        offset = -4 * bump(bn::fixed(local - fall_frames) / bounce_frames);
                    }

                    sprite->set_position(square_position(i) + bn::fixed_point(0, offset));
                }
            }

            tick(f);
        }
    }

    // Checkmate: the beaten king wobbles, then topples over
    template<typename Tick>
    void animate_topple(int king, Tick&& tick)
    {
        bn::sprite_ptr* sprite = piece_sprite(king);

        if(! sprite)
        {
            return;
        }

        bn::fixed_point base = square_position(king);

        // wobble in time with the tom fill (about 28 frames)
        for(int f = 0; f < 28; ++f)
        {
            bn::fixed wobble = 12 * bn::degrees_lut_sin_safe(f * 50) * (bn::fixed(28 - f) / 28);
            sprite->set_rotation_angle_safe(wobble);
            tick(f);
        }

        // fall over on the kick
        constexpr int fall = 12;

        for(int f = 1; f <= fall; ++f)
        {
            bn::fixed t = bn::fixed(f) / fall;
            t = t * t;
            sprite->set_rotation_angle_safe(90 * t);
            sprite->set_position(base + bn::fixed_point(-3 * t, 4 * t));
            tick(28 + f);
        }
    }

    // The given side's pieces do a Mexican wave across the board
    template<typename Tick>
    void animate_wave(int side, Tick&& tick)
    {
        constexpr int hop_frames = 12;
        constexpr int column_delay = 3;

        for(int f = 0; f < 7 * column_delay + hop_frames; ++f)
        {
            for(int i = 0; i < 64; ++i)
            {
                bn::sprite_ptr* sprite = piece_sprite(i);
                mc::square_info info = mc::square(i);

                if(sprite && info.side == side && info.type != mc::KING)
                {
                    int local = f - display_col(i) * column_delay;
                    bn::fixed lift = local >= 0 && local < hop_frames ? 6 * bump(bn::fixed(local) / hop_frames) : 0;
                    sprite->set_position(square_position(i) - bn::fixed_point(0, lift));
                }
            }

            tick();
        }
    }

    // Both kings hop (draws)
    template<typename Tick>
    void animate_kings_hop(Tick&& tick)
    {
        for(int hop = 0; hop < 2; ++hop)
        {
            for(int f = 0; f <= 10; ++f)
            {
                for(int side : { int(mc::WHITE), int(mc::BLACK) })
                {
                    int king = rules::king_square(side);

                    if(bn::sprite_ptr* sprite = piece_sprite(king))
                    {
                        sprite->set_position(square_position(king) - bn::fixed_point(0, 4 * bump(bn::fixed(f) / 10)));
                    }
                }

                tick();
            }
        }
    }

    void show_selection(int from)
    {
        clear_selection();

        _selected = board_sprite(bn::sprite_items::marks, square_position(from), mark_selected, z_selected);
        _lifted = from;
        _lift_frame = 0;

        for(int i = 0; i < legal.count; ++i)
        {
            if(legal.moves[i].from == from && _hints.size() < _hints.max_size())
            {
                int to = legal.moves[i].to;
                bool capture = mc::square(to).type != mc::EMPTY ||
                        (mc::square(from).type == mc::PAWN && (from & 7) != (to & 7));
                _hints.push_back(board_sprite(bn::sprite_items::marks, square_position(to),
                                              capture ? mark_capture : mark_dot, z_hint));
            }
        }
    }

    void clear_selection()
    {
        if(bn::sprite_ptr* sprite = piece_sprite(_lifted))
        {
            sprite->set_position(square_position(_lifted));
        }

        _lifted = -1;
        _selected.reset();
        _hints.clear();
    }

    void set_cursor_visible(bool visible)
    {
        _cursor.set_visible(visible);
    }

    void set_cursor(int dcol, int drow)
    {
        _cursor.set_position(display_position(dcol, drow));
    }

    // Per-frame animation: cursor pulse, lifted piece bob, check mark pulse
    void update()
    {
        ++_cursor_frame;

        if(_cursor_frame % 20 == 0)
        {
            _cursor.set_tiles(bn::sprite_items::marks.tiles_item(), mark_cursor + (_cursor_frame / 20) % 2);
        }

        if(bn::sprite_ptr* sprite = piece_sprite(_lifted))
        {
            // rise quickly, then bob gently
            ++_lift_frame;
            bn::fixed rise = bn::min(bn::fixed(_lift_frame), bn::fixed(4)) / 4;
            bn::fixed bob = bn::degrees_lut_sin_safe(_lift_frame * 6) / 2;
            sprite->set_position(square_position(_lifted) - bn::fixed_point(0, rise * 3 + bob));
        }

        if(_check)
        {
            _check->set_scale(1 + bn::fixed(0.08) * (1 + bn::degrees_lut_sin_safe(_cursor_frame * 8)));
        }
    }

private:
    bn::vector<bn::sprite_ptr, 8> _rank_labels;
    bn::vector<bn::sprite_ptr, 32> _pieces;
    int _piece_at[64];
    bn::vector<bn::sprite_ptr, 2> _last;
    bn::vector<bn::sprite_ptr, 32> _hints;
    bn::optional<bn::sprite_ptr> _selected;
    bn::optional<bn::sprite_ptr> _check;
    bn::sprite_ptr _cursor = make_cursor();
    int _cursor_frame = 0;
    int _lifted = -1;
    int _lift_frame = 0;

    // Pieces nearest the middle of the board land last
    static int drop_delay(int index)
    {
        int row = display_row(index);
        int from_edge = row < 4 ? row : 7 - row;
        return display_col(index) * 2 + from_edge * 6;
    }

    static bn::sprite_ptr make_cursor()
    {
        bn::sprite_ptr cursor = board_sprite(bn::sprite_items::marks, bn::fixed_point(), mark_cursor, z_cursor);
        cursor.set_visible(false);
        return cursor;
    }
};

// ---------------------------------------------------------------------------
// D-pad with key repeat
// ---------------------------------------------------------------------------
class dpad_repeat
{

public:
    // Returns true when the key should act this frame
    bool fire(bn::keypad::key_type key, int& counter)
    {
        if(bn::keypad::pressed(key))
        {
            counter = 0;
            return true;
        }

        if(bn::keypad::held(key))
        {
            ++counter;
            return counter > 14 && (counter - 14) % 4 == 0;
        }

        return false;
    }

    int up = 0, down = 0, left = 0, right = 0;
};

// ---------------------------------------------------------------------------
// Undo history (kept in EWRAM)
// ---------------------------------------------------------------------------
constexpr int undo_capacity = 48;
BN_DATA_EWRAM_BSS mc::state_blob undo_stack[undo_capacity];
int undo_count = 0;

void push_undo()
{
    if(undo_count == undo_capacity)
    {
        for(int i = 1; i < undo_capacity; ++i)
        {
            undo_stack[i - 1] = undo_stack[i];
        }

        --undo_count;
    }

    mc::save_state(undo_stack[undo_count++]);
}

bool pop_undo()
{
    if(undo_count == 0)
    {
        return false;
    }

    mc::load_state(undo_stack[--undo_count]);
    return true;
}

// ---------------------------------------------------------------------------
// The game
// ---------------------------------------------------------------------------
class game_type
{

public:
    game_type() :
        _text(crumpy::font),
        _sidebar(_text)
    {
        _text.set_z_order(0);
    }

    [[noreturn]] void run()
    {
        while(true)
        {
            menu();
            play();
        }
    }

    // Called from the engine while it is thinking
    void thinking_tick()
    {
        ++_think_frames;

        if(_think_frames % 4 == 0)
        {
            static constexpr const char* dots[] = { "Thinking", "Thinking.", "Thinking..", "Thinking..." };
            _sidebar.set(4, dots[(_think_frames / 4) % 4], false);
        }

        bn::core::update();
    }

private:
    bn::sprite_text_generator _text;
    sidebar_type _sidebar;
    bn::optional<board_view> _view;
    dpad_repeat _dpad;
    int _cursor_col = 4;
    int _cursor_row = 6;
    int _think_frames = 0;
    uint32_t _frame_counter = 0;
    uint32_t _debug_nodes = 0;

    void frame()
    {
        ++_frame_counter;

        if(_view)
        {
            _view->update();
        }

        if(sound_frames > 0)
        {
            --sound_frames;
        }

        bn::core::update();
    }

    // Shake the board for 'frames' frames, easing off
    void shake(int frames, int amplitude)
    {
        for(int f = 0; f < frames; ++f)
        {
            shake_step(f, frames, amplitude);
            frame();
        }

        board_camera->set_position(0, 0);
    }

    static void shake_step(int f, int frames, int amplitude)
    {
        static constexpr int xs[] = { 1, -1, 1, 0, -1, 1, -1, 0 };
        static constexpr int ys[] = { 0, 1, -1, 1, 0, -1, 1, -1 };
        int a = (amplitude * (frames - f) + frames - 1) / frames;
        board_camera->set_position(xs[f % 8] * a, ys[f % 8] * a);
    }

    // Lets the last sound effect finish: the audio mixer only runs when a frame
    // is drawn, so it would stutter if the AI started thinking straight away.
    void wait_for_sounds()
    {
        while(sound_frames > 0)
        {
            frame();
        }
    }

    // -----------------------------------------------------------------------
    // Title / options menu (in the sidebar, over the starting position)
    // -----------------------------------------------------------------------
    void menu()
    {
        mc::new_game(rng_state);
        ai::new_game();
        undo_count = 0;

        _view.reset();
        _view.emplace();
        _view->rebuild_pieces();
        _sidebar.clear();

        static constexpr const char* mode_names[] = { "White", "Black", "2 Player" };
        int option = 2;

        while(true)
        {
            _sidebar.set(0, "Crumpy's");
            _sidebar.set(1, "Chess");
            _sidebar.set(3, "Play as");
            _sidebar.set(4, bn::string<24>(option == 0 ? "< " : "") + mode_names[int(settings.mode)] +
                         (option == 0 ? " >" : ""));

            if(settings.mode == mode_type::two_player)
            {
                _sidebar.set(6, "");
                _sidebar.set(7, "");
            }
            else
            {
                _sidebar.set(6, "Level");
                _sidebar.set(7, bn::string<24>(option == 1 ? "< " : "") + levels[settings.level].name +
                             (option == 1 ? " >" : ""));
            }

            _sidebar.set(9, option == 2 ? "> Start <" : "Start");

            bool changed = false;

            while(! changed)
            {
                frame();

                int delta = 0;

                bool skip_level = settings.mode == mode_type::two_player;

                if(bn::keypad::up_pressed())
                {
                    option = (option + 2) % 3;
                    option = (skip_level && option == 1) ? 0 : option;
                    changed = true;
                    play_sfx(bn::sound_items::sfx_select, 50);
                }
                else if(bn::keypad::down_pressed())
                {
                    option = (option + 1) % 3;
                    option = (skip_level && option == 1) ? 2 : option;
                    changed = true;
                    play_sfx(bn::sound_items::sfx_select, 50);
                }
                else if(bn::keypad::left_pressed())
                {
                    delta = -1;
                }
                else if(bn::keypad::right_pressed() || (bn::keypad::a_pressed() && option != 2))
                {
                    delta = 1;
                }
                else if((bn::keypad::a_pressed() || bn::keypad::start_pressed()))
                {
                    // seed from how long the player sat on the menu
                    rng_state ^= _frame_counter * 2654435761u;
                    return;
                }

                if(delta)
                {
                    play_sfx(bn::sound_items::sfx_select, 50, -1, 1, bn::fixed(0.8));

                    if(option == 0)
                    {
                        settings.mode = mode_type((int(settings.mode) + 3 + delta) % 3);
                        _view->refresh_labels();
                        _view->rebuild_pieces();
                    }
                    else if(option == 1)
                    {
                        settings.level = (settings.level + level_count + delta) % level_count;
                    }

                    changed = true;
                }
            }
        }
    }

    // -----------------------------------------------------------------------
    // Playing
    // -----------------------------------------------------------------------
    void play()
    {
        mc::new_game(rng_state);
        ai::new_game();
        undo_count = 0;
        _view->refresh_labels();
        _view->rebuild_pieces();
        _sidebar.clear();
        _sidebar.set(0, "Crumpy's");
        _sidebar.set(1, "Chess");

        _view->animate_drop_in([this](int f) {
            if(f == 14)
            {
                play_sfx(bn::sound_items::sfx_start, 360);
            }

            frame();
        });

        _cursor_col = 4;
        _cursor_row = 6;

        while(true)
        {
            rules::legal_moves(legal);
            rules::outcome result = rules::evaluate_position(legal);

            if(result != rules::outcome::playing)
            {
                if(! game_over(result))
                {
                    return;
                }

                continue;   // undone: carry on
            }

            int side = mc::side_to_move();
            int from = -1;
            int to = -1;
            bool quit = false;

            if(is_human(side))
            {
                if(! human_move(from, to, quit))
                {
                    if(quit)
                    {
                        return;
                    }

                    continue;   // undo or other redraw
                }

                push_undo();
            }
            else
            {
                computer_move(from, to);
            }

            if(play_move(from, to))
            {
                // threefold repetition (as counted by MicroChess)
                if(! game_over(rules::outcome::repetition))
                {
                    return;
                }
            }
        }
    }

    void show_status()
    {
        int side = mc::side_to_move();
        _sidebar.clear();
        _sidebar.set(0, "Crumpy's");
        _sidebar.set(1, "Chess");

        bn::string<24> turn = side == mc::WHITE ? "White" : "Black";

        if(settings.mode != mode_type::two_player)
        {
            turn += is_human(side) ? " (you)" : " (CPU)";
        }

        _sidebar.set(3, turn);
        _sidebar.set(4, rules::in_check() ? "Check!" : "");

        bn::string<24> move = "Move ";
        move += bn::to_string<8>(mc::move_number() / 2 + 1);
        _sidebar.set(6, move);

        if(settings.mode != mode_type::two_player)
        {
            _sidebar.set(7, levels[settings.level].name);
        }

        _sidebar.set(10, "START menu");

        #ifdef CRUMPY_DEBUG
        _sidebar.set(9, bn::to_string<16>(_debug_nodes));
        #endif
    }

    void show_cursor_square()
    {
        int index = index_from_display(_cursor_col, _cursor_row);
        bn::string<8> name;
        name += char('A' + (index & 7));
        name += char('0' + (8 - (index >> 3)));
        _sidebar.set(8, name);
    }

    // Returns true with a move, false for undo/quit (quit set when leaving)
    bool human_move(int& from, int& to, bool& quit)
    {
        show_status();
        _view->set_cursor_visible(true);
        _view->set_cursor(_cursor_col, _cursor_row);
        show_cursor_square();

        int selected = -1;

        while(true)
        {
            frame();

            bool moved = false;

            if(_dpad.fire(bn::keypad::key_type::LEFT, _dpad.left) && _cursor_col > 0)
            {
                --_cursor_col;
                moved = true;
            }

            if(_dpad.fire(bn::keypad::key_type::RIGHT, _dpad.right) && _cursor_col < 7)
            {
                ++_cursor_col;
                moved = true;
            }

            if(_dpad.fire(bn::keypad::key_type::UP, _dpad.up) && _cursor_row > 0)
            {
                --_cursor_row;
                moved = true;
            }

            if(_dpad.fire(bn::keypad::key_type::DOWN, _dpad.down) && _cursor_row < 7)
            {
                ++_cursor_row;
                moved = true;
            }

            if(moved)
            {
                _view->set_cursor(_cursor_col, _cursor_row);
                show_cursor_square();
            }

            int index = index_from_display(_cursor_col, _cursor_row);

            if(bn::keypad::a_pressed())
            {
                mc::square_info info = mc::square(index);

                if(selected >= 0 && legal.contains(selected, index))
                {
                    from = selected;
                    to = index;
                    _view->clear_selection();
                    _view->set_cursor_visible(false);
                    return true;
                }

                if(info.type != mc::EMPTY && info.side == mc::side_to_move())
                {
                    selected = index;
                    _view->show_selection(selected);
                    play_sfx(bn::sound_items::sfx_select, 50, _cursor_col);
                }
                else if(selected >= 0)
                {
                    selected = -1;
                    _view->clear_selection();
                    play_sfx(bn::sound_items::sfx_select, 50, _cursor_col, bn::fixed(0.7), bn::fixed(0.75));
                }
            }
            else if(bn::keypad::b_pressed() && selected >= 0)
            {
                selected = -1;
                _view->clear_selection();
                play_sfx(bn::sound_items::sfx_select, 50, _cursor_col, bn::fixed(0.7), bn::fixed(0.75));
            }
            else if(bn::keypad::l_pressed())
            {
                if(undo())
                {
                    _view->clear_selection();
                    return false;
                }
            }
            else if(bn::keypad::start_pressed())
            {
                _view->clear_selection();
                _view->set_cursor_visible(false);

                switch(pause_menu())
                {

                case 0:     // resume
                    show_status();
                    show_cursor_square();
                    _view->set_cursor_visible(true);
                    selected = -1;
                    break;

                case 1:     // undo
                    undo();
                    return false;

                default:    // new game
                    quit = true;
                    return false;
                }
            }
        }
    }

    bool undo()
    {
        // In one-player games roll back to the player's previous turn
        if(! pop_undo())
        {
            return false;
        }

        ai::resync();

        play_sfx(bn::sound_items::sfx_undo, 90);
        _view->rebuild_pieces();
        return true;
    }

    // 0 resume, 1 undo, 2 new game
    int pause_menu()
    {
        static constexpr const char* items[] = { "Resume", "Undo", "New game" };
        int option = 0;

        _sidebar.clear();
        _sidebar.set(0, "Paused");

        while(true)
        {
            for(int i = 0; i < 3; ++i)
            {
                bn::string<24> line;

                if(i == option)
                {
                    line = "> ";
                }

                line += items[i];

                if(i == 1 && undo_count == 0)
                {
                    line += " -";
                }

                _sidebar.set(2 + i * 2, line, false);
            }

            frame();

            if(bn::keypad::up_pressed())
            {
                option = (option + 2) % 3;
                play_sfx(bn::sound_items::sfx_select, 50);
            }
            else if(bn::keypad::down_pressed())
            {
                option = (option + 1) % 3;
                play_sfx(bn::sound_items::sfx_select, 50);
            }
            else if(bn::keypad::a_pressed())
            {
                if(option != 1 || undo_count > 0)
                {
                    return option;
                }
            }
            else if(bn::keypad::b_pressed() || bn::keypad::start_pressed())
            {
                return 0;
            }
        }
    }

    void computer_move(int& from, int& to)
    {
        wait_for_sounds();
        show_status();
        _view->set_cursor_visible(false);

        _think_frames = 0;
        _sidebar.set(4, "Thinking", false);

        // Show the status before the search starts
        bn::core::update();

        if(! ai::think(levels[settings.level].search, allowed_root_move, from, to))
        {
            // Should not happen, but never get stuck: take any legal move,
            // preferring captures
            int pick = int(rng_state % uint32_t(legal.count));

            for(int i = 0; i < legal.count; ++i)
            {
                if(mc::square(legal.moves[i].to).type != mc::EMPTY)
                {
                    pick = i;
                    break;
                }
            }

            from = legal.moves[pick].from;
            to = legal.moves[pick].to;
        }

        _sidebar.set(4, "");

        #ifdef CRUMPY_DEBUG
        _debug_nodes = ai::last_think_nodes();
        #endif

        // Put the cursor where the computer moved, ready for the reply
        _cursor_col = display_col(to);
        _cursor_row = display_row(to);
    }

    // Animate and apply; returns true when MicroChess flags a repetition
    bool play_move(int from, int to)
    {
        bool capture = mc::square(to).type != mc::EMPTY ||
                (mc::square(from).type == mc::PAWN && (from & 7) != (to & 7));
        int column = display_col(to);

        _view->animate_move(from, to, [capture, column]{
            if(capture)
            {
                play_sfx(bn::sound_items::sfx_capture, 200, column);
            }
            else
            {
                play_sfx(bn::sound_items::sfx_move, 110, column);
            }
        }, [this]{ frame(); });

        mc::move_result result = mc::apply_move(from, to);
        ai::moved(from, to);
        _view->rebuild_pieces();

        if(result.promotion)
        {
            _view->animate_promotion(to, [this]{ frame(); });
        }

        if(rules::in_check())
        {
            // checkmate gets its own fanfare on the game over screen
            rules::legal_moves(legal);

            if(legal.count > 0)
            {
                play_sfx(bn::sound_items::sfx_check, 365, column);
                frame();
                frame();
                shake(10, 2);
            }
        }

        return result.repetition;
    }

    // Returns false to go back to the menu, true if the player undid
    bool game_over(rules::outcome outcome)
    {
        _view->set_cursor_visible(false);
        _view->clear_selection();
        _sidebar.clear();

        int loser = mc::side_to_move();

        switch(outcome)
        {

        case rules::outcome::checkmate:
            _sidebar.set(0, "Checkmate!");
            _sidebar.set(2, loser == mc::WHITE ? "Black wins" : "White wins");

            if(settings.mode != mode_type::two_player)
            {
                _sidebar.set(3, is_human(loser) ? "Unlucky!" : "Well played!");
            }
            break;

        case rules::outcome::stalemate:
            _sidebar.set(0, "Stalemate");
            _sidebar.set(2, "Draw");
            break;

        case rules::outcome::insufficient_material:
            _sidebar.set(0, "Draw");
            _sidebar.set(2, "No mating");
            _sidebar.set(3, "material");
            break;

        default:
            _sidebar.set(0, "Draw");
            _sidebar.set(2, "Repetition");
            break;
        }

        if(outcome == rules::outcome::checkmate)
        {
            play_sfx(bn::sound_items::sfx_checkmate, 1560);
            _view->animate_topple(rules::king_square(loser), [this](int f) {
                // big shake on the kick drum
                if(f >= 28 && f < 28 + 20)
                {
                    shake_step(f - 28, 20, 4);
                }

                frame();
            });

            for(int f = 12; f < 20; ++f)
            {
                shake_step(f, 20, 4);
                frame();
            }

            board_camera->set_position(0, 0);
            _view->animate_wave(loser == mc::WHITE ? mc::BLACK : mc::WHITE, [this]{ frame(); });
        }
        else
        {
            play_sfx(bn::sound_items::sfx_draw, 630);
            _view->animate_kings_hop([this]{ frame(); });
        }

        _sidebar.set(7, "A: new game");

        if(undo_count > 0)
        {
            _sidebar.set(8, "L: undo");
        }

        while(true)
        {
            frame();

            if(bn::keypad::a_pressed() || bn::keypad::start_pressed())
            {
                return false;
            }

            if(bn::keypad::l_pressed() && undo())
            {
                return true;
            }
        }
    }
};

game_type* game_instance = nullptr;

}

// ---------------------------------------------------------------------------
// MicroChess platform hooks
// ---------------------------------------------------------------------------
uint32_t mc_platform_millis()
{
    // The engine asks for the time on nearly every square it looks at, so keep
    // this cheap: constant divisions only (the compiler turns them into
    // multiplies), no 64-bit maths.
    static uint32_t millis = 0;
    static uint32_t remainder_ticks = 0;
    constexpr uint32_t ticks_per_ms = uint32_t(bn::timers::ticks_per_second()) / 1000;

    if(engine_timer)
    {
        remainder_ticks += uint32_t(engine_timer->elapsed_ticks_with_restart());
        millis += remainder_ticks / ticks_per_ms;
        remainder_ticks %= ticks_per_ms;
    }

    return millis;
}

uint32_t mc_poll_count = 0;

void mc_platform_poll()
{
    ++mc_poll_count;

    // Called very often from inside the search. Every 100ms let the front-end
    // animate the "Thinking" text and run a frame; each frame waits for VBlank,
    // so doing this less often leaves more time for the search.
    static uint32_t calls = 0;

    if(++calls % 64)
    {
        return;
    }

    static uint32_t last = 0;
    uint32_t now = mc_platform_millis();

    if(now - last >= 100 && game_instance)
    {
        last = now;
        game_instance->thinking_tick();
    }
}

void mc_platform_seed(uint32_t seed)
{
    rng_state = seed ? seed : 0x1234567;
}

uint32_t mc_platform_rand()
{
    // xorshift32
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

#ifdef CRUMPY_BENCH
void run_benchmark();
#endif

int main()
{
    bn::core::init();

    engine_timer.emplace();

    #ifdef CRUMPY_BENCH
    run_benchmark();
    #endif

    board_camera = bn::camera_ptr::create(0, 0);
    bn::regular_bg_ptr board_bg = bn::regular_bg_items::chess_board.create_bg(8, 48);
    board_bg.set_camera(*board_camera);

    static game_type game;
    game_instance = &game;
    ai::set_poll([]{ game_instance->thinking_tick(); });
    game.run();
}
